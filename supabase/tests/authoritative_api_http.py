"""Exercise the disabled-by-default RPCs through an isolated PostgREST process."""
from base64 import urlsafe_b64encode
from concurrent.futures import ThreadPoolExecutor
import hashlib
import hmac
import json
import os
import secrets
import subprocess
import time
from urllib.error import HTTPError, URLError
from urllib.request import Request, urlopen
from uuid import uuid4

BASE_URL = os.environ["AMUSLATE_TEST_POSTGREST_URL"]
SECRET = os.environ["AMUSLATE_TEST_POSTGREST_SECRET"].encode()
ACCOUNT_FUNCTIONS = (
    "public.get_my_account(),public.register_player_account(text,text,text,text),"
    "public.set_my_display_preference(text),public.find_player_by_username(text)"
)
CLIENT_FUNCTIONS = (
    "public.start_authoritative_match(uuid,uuid,integer),"
    "public.apply_authoritative_command(uuid,uuid,integer,jsonb),"
    "public.quit_authoritative_match(uuid,uuid,integer),"
    "public.cancel_authoritative_match(uuid,uuid,integer),"
    "public.get_authoritative_match(uuid),"
    "public.list_authoritative_matches(integer,timestamptz,uuid)"
)


def sql(statement):
    return subprocess.run(
        ["psql", "-X", "-qAt", "-v", "ON_ERROR_STOP=1", "-c", statement],
        check=True, capture_output=True, text=True, timeout=15,
    ).stdout.strip()


def token(account, role="authenticated"):
    def encode(value):
        return urlsafe_b64encode(value).rstrip(b"=")

    header = encode(b'{"alg":"HS256","typ":"JWT"}')
    claims = {
        "sub": str(account), "role": role,
        "exp": int(time.time()) + 180, "session_id": str(uuid4()),
    }
    message = header + b"." + encode(json.dumps(claims).encode())
    return (message + b"." + encode(hmac.digest(SECRET, message, hashlib.sha256))).decode()


def request(path, payload=None, bearer=None, **extra_headers):
    headers = {"Content-Type": "application/json", **extra_headers}
    if bearer:
        headers["Authorization"] = f"Bearer {bearer}"
    req = Request(BASE_URL + path, headers=headers, data=None if payload is None else json.dumps(payload).encode())
    try:
        with urlopen(req, timeout=10) as response:
            return response.status, json.load(response)
    except HTTPError as exc:
        return exc.code, json.load(exc)


def rpc(name, payload, bearer=None, status=200, code=None):
    got, body = request("/rpc/" + name, payload, bearer)
    assert got == status, (name, got, body)
    if code:
        assert body["code"] == code, (name, body)
    return body


def wait_for_postgrest():
    deadline = time.monotonic() + 20
    while time.monotonic() < deadline:
        try:
            if request("/")[0] == 200:
                return
        except URLError:
            pass
        time.sleep(0.2)
    raise AssertionError("Isolated PostgREST server did not become ready")


def check_scoped_admin():
    operator = uuid4()
    ordinary = uuid4()
    values = f"('{operator}'),('{ordinary}')"
    sql(f"insert into auth.users(id) values {values}; "
        "insert into public.profiles(id,display_name,role) values "
        f"('{operator}','http-admin-{operator}','admin'),('{ordinary}','http-user-{ordinary}','user'); "
        f"select private.set_admin_permission('{operator}','groups.manage',true); "
        f"select private.set_admin_permission('{operator}','restrictions.manage',true); "
        f"select private.set_admin_permission('{operator}','audit.read',true)")
    admin = token(operator)
    player = token(ordinary)
    name = {"p_name": "HTTP scoped group"}
    rpc("admin_create_group", name, player, status=403, code="42501")
    group = rpc("admin_create_group", name, admin)
    assert rpc("admin_set_group_member", {"p_group_id": group, "p_account_id": str(ordinary),
        "p_is_member": True}, admin) is True
    rule = rpc("admin_create_game_restriction", {"p_game_id": "connect_four", "p_account_id": None,
        "p_group_id": group, "p_reason": "data-minimization-marker"}, admin)
    page = rpc("admin_audit_page", {"p_limit": 1}, admin)
    assert page[0]["actor_id"] == str(operator) and page[0]["after_state"]["restriction_id"] == rule
    assert "data-minimization-marker" not in json.dumps(page)
    older = rpc("admin_audit_page", {"p_before_id": page[0]["id"], "p_limit": 1}, admin)
    assert older[0]["resource"] == "group_members"
    rpc("admin_audit_page", {}, player, status=403, code="42501")
    status, body = request("/groups", {"name": "bypass"}, admin)
    assert status == 403 and body["code"] == "42501", body
    assert rpc("admin_delete_game_restriction", {"p_restriction_id": rule}, admin) is True
    assert rpc("admin_delete_group", {"p_group_id": group}, admin) is True
    print("SCOPED_ADMIN_HTTP_PASSED: scopes, private audit cursor, denied direct writes")


def check_owner_cloud_checkpoints():
    owner, other = uuid4(), uuid4()
    game = {"p_game_id": "cloud-checkpoint-fixture"}
    sql(f"insert into auth.users(id) values ('{owner}'),('{other}'); "
        "insert into public.profiles(id,display_name,role) values "
        f"('{owner}','cloud-owner-{owner}','user'),('{other}','cloud-other-{other}','admin'); "
        "insert into public.games(id,title,category) values "
        "('cloud-checkpoint-fixture','Cloud checkpoint fixture','grid_strategy') on conflict(id) do nothing")
    owner_bearer, other_bearer = token(owner), token(other)
    rpc("get_my_cloud_checkpoint", game, status=401, code="42501")
    assert rpc("get_my_cloud_checkpoint", game, owner_bearer)["revision"] == 0
    assert rpc("get_my_cloud_checkpoint", game, other_bearer)["state"] is None
    writes = [{**game, "p_action_id": str(uuid4()), "p_expected_revision": 0,
               "p_schema_version": 1, "p_state": {"position": position}} for position in (1, 2)]

    def send(write):
        return request("/rpc/write_my_cloud_checkpoint", write, owner_bearer)

    with ThreadPoolExecutor(max_workers=2) as pool:
        responses = list(pool.map(send, writes))
    won = [(body, write) for (status, body), write in zip(responses, writes) if status == 200]
    lost = [body for status, body in responses if status == 409]
    assert len(won) == len(lost) == 1 and lost[0]["code"] == "PT409", responses
    receipt, winner = won[0]
    assert receipt["revision"] == 1
    assert send(winner) == (200, receipt)
    assert rpc("get_my_cloud_checkpoint", game, owner_bearer)["state"] == winner["p_state"]
    assert rpc("get_my_cloud_checkpoint", game, other_bearer)["revision"] == 0
    erase = {**game, "p_action_id": str(uuid4()), "p_expected_revision": 1,
             "p_schema_version": None, "p_state": None}
    assert rpc("write_my_cloud_checkpoint", erase, owner_bearer)["revision"] == 2
    status, conflict = send(winner)
    assert status == 409 and conflict["code"] == "PT409"
    sql(f"delete from auth.users where id='{owner}'")
    rpc("get_my_cloud_checkpoint", game, owner_bearer, status=403, code="42501")
    print("CLOUD_CHECKPOINT_HTTP_PASSED: concurrent initial revision, replay, privacy, undo prevention and erasure")


def device_edge(endpoint, body, device_token=None, status=200):
    environment = dict(
        os.environ, SUPABASE_URL=BASE_URL, SUPABASE_SECRET_KEY=token(uuid4(), "service_role"),
    )
    process = subprocess.run(
        ["deno", "run", "--allow-read=supabase/functions", "--allow-env",
         "--allow-net=127.0.0.1:3106", "supabase/tests/postgrest_device_edge.ts"],
        input=json.dumps({"endpoint": endpoint, "body": body, "deviceToken": device_token}),
        env=environment, capture_output=True, text=True, timeout=20,
    )
    assert process.returncode == 0, process.stderr
    response = json.loads(process.stdout)
    assert response["status"] == status, response
    return response["body"]


def check_device_pairing():
    operator, owner, outsider, attempt = uuid4(), uuid4(), uuid4(), uuid4()
    users = ",".join(f"('{account}')" for account in (operator, owner, outsider))
    sql(f"insert into auth.users(id) values {users}; "
        "insert into public.profiles(id,display_name,role) values "
        f"('{operator}','http-provision-{operator}','admin'),('{owner}','http-owner-{owner}','user'),"
        f"('{outsider}','http-outsider-{outsider}','user'); "
        f"select private.set_admin_permission('{operator}','devices.provision',true)")
    operator_bearer, owner_bearer, outsider_bearer = token(operator), token(owner), token(outsider)
    uid = f"ESP32-{attempt.hex[:16]}"
    provision = {"p_hardware_uid": uid, "p_friendly_name": "Pairing fixture"}
    enrollment = rpc("admin_provision_device", provision, operator_bearer)
    setup_key = enrollment["setup_key"]
    code, poll_secret, checkin_token = secrets.token_hex(8), secrets.token_hex(32), secrets.token_hex(32)
    digest = lambda value: hashlib.sha256(value.encode()).hexdigest()
    begin = {
        "p_hardware_uid": uid, "p_setup_key": setup_key, "p_attempt_id": str(attempt),
        "p_display_code_hash": digest(code), "p_poll_secret_hash": digest(poll_secret),
        "p_checkin_token_hash": digest(checkin_token),
    }
    rpc("begin_device_pairing", begin, owner_bearer, status=403, code="42501")
    device_request = {"action": "begin", **{key.removeprefix("p_"): value for key, value in begin.items()}}
    pending = device_edge("device-pairing", device_request)
    assert pending["state"] == "pending" and pending["device_id"] == enrollment["device_id"]
    assert device_edge("device-pairing", device_request) == pending
    poll = {"action": "poll", "attempt_id": str(attempt), "poll_secret": poll_secret}
    assert device_edge("device-pairing", poll) == pending
    confirm = {"p_hardware_uid": uid, "p_display_code": code}
    paired = rpc("confirm_device_pairing", confirm, owner_bearer)
    assert paired["state"] == "paired" and paired["device_id"] == enrollment["device_id"]
    assert "checkin_token" not in paired and "owner_id" not in paired
    assert rpc("confirm_device_pairing", confirm, owner_bearer) == paired
    assert rpc("list_my_paired_devices", {}, owner_bearer)[0]["device_id"] == paired["device_id"]
    assert rpc("list_my_paired_devices", {}, outsider_bearer) == []
    rpc("confirm_device_pairing", confirm, outsider_bearer, status=403, code="42501")
    rpc("revoke_device_pairing", {"p_device_id": paired["device_id"]}, outsider_bearer, status=403, code="42501")
    assert device_edge("device-pairing", poll) == paired
    heartbeat = {
        "device_id": paired["device_id"], "battery_pct": 85,
        "observed_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
    }
    checkin = device_edge("device-check-in", heartbeat, checkin_token)
    assert checkin["accepted"] and not checkin["directives"]["location_tracking_enabled"]
    assert rpc("revoke_device_pairing", {"p_device_id": paired["device_id"]}, owner_bearer) is True
    assert rpc("list_my_paired_devices", {}, owner_bearer) == []
    device_edge("device-pairing", poll, status=403)
    device_edge("device-check-in", heartbeat, checkin_token, status=401)
    print("DEVICE_PAIRING_HTTP_PASSED: real Edge and PostgREST pairing, check-in and revoke")


def main():
    wait_for_postgrest()
    creator, guest, outsider = uuid4(), uuid4(), uuid4()
    actor_a, second_device_a, actor_b, actor_c = token(creator), token(creator), token(guest), token(outsider)
    values = ",".join(f"('{account}')" for account in (creator, guest, outsider))
    profiles = ",".join(f"('{account}','http-{account}')" for account in (creator, guest, outsider))
    sql(f"insert into auth.users(id) values {values}; "
        f"insert into public.profiles(id,display_name) values {profiles}; "
        "insert into public.games(id,title,category,min_players,max_players,supported_modes) "
        "values('connect_four','Connect Four','grid_strategy',2,2,array['online']) on conflict(id) do nothing")

    rpc("list_authoritative_matches", {}, actor_a, status=403, code="42501")
    rpc("get_my_account", {}, actor_a, status=403, code="42501")
    sql(f"grant execute on function {CLIENT_FUNCTIONS},{ACCOUNT_FUNCTIONS} to authenticated")
    try:
        username = "u_" + creator.hex[:16]
        guest_username = "u_" + guest.hex[:16]
        enrollment = {"p_first_name": "Sam", "p_last_name": "Hill", "p_username": username}
        account = rpc("register_player_account", enrollment, actor_a)
        assert account["display_preference"] == "username"
        assert rpc("get_my_account", {}, second_device_a) == account
        rpc("register_player_account", {
            **enrollment, "p_last_name": "Vale", "p_username": guest_username,
            "p_display_preference": "first_name",
        }, actor_b)
        assert rpc("find_player_by_username", {"p_username": guest_username.upper()}, actor_a) == {
            "account_id": str(guest), "username": guest_username,
        }
        assert rpc("find_player_by_username", {"p_username": "Vale"}, actor_a) is None
        rpc("list_authoritative_matches", {}, status=401, code="42501")
        rpc("list_authoritative_matches", {}, "isolated-device-token", status=401)
        payload = {
            "p_action_id": str(uuid4()), "p_game_id": "connect_four",
            "p_game_mode": "online", "p_invited_users": [str(guest)],
        }
        match = rpc("create_match", payload, actor_a)["match_id"]
        match_arg = {"p_match_id": match}
        assert rpc("accept_match_invitation", match_arg, actor_b)["version"] == 2
        start = {**match_arg, "p_action_id": str(uuid4()), "p_expected_version": 2}
        assert rpc("start_authoritative_match", start, actor_a)["version"] == 3
        assert rpc("set_my_display_preference", {"p_display_preference": "first_name"}, second_device_a)
        initial = rpc("get_authoritative_match", match_arg, actor_b)
        assert [seat["display_name"] for seat in initial["seats"]] == ["Sam Hill", "Sam Vale"]
        assert request(f"/matches?id=eq.{match}", bearer=actor_a) == (200, [])
        rpc("get_authoritative_match", match_arg, actor_c, status=403, code="42501")
        status, body = request("/rpc/poll_authoritative_ai_worker", {}, actor_a, **{"Content-Profile": "private"})
        assert status == 406 and body["code"] == "PGRST106", body

        command = {
            **match_arg, "p_action_id": str(uuid4()),
            "p_expected_version": 3, "p_command": {"column": 0},
        }
        with ThreadPoolExecutor(max_workers=2) as pool:
            receipts = list(pool.map(
                lambda bearer: rpc("apply_authoritative_command", command, bearer),
                (actor_a, second_device_a),
            ))
        assert receipts[0] == receipts[1] and receipts[0]["version"] == 4
        rpc("apply_authoritative_command", {**command, "p_command": {"column": 1}}, actor_a,
            status=400, code="22023")

        quit_request = {**match_arg, "p_action_id": str(uuid4()), "p_expected_version": 4}
        quit_ack = rpc("quit_authoritative_match", quit_request, actor_b)
        assert quit_ack["version"] == 5
        assert rpc("quit_authoritative_match", quit_request, actor_b) == quit_ack
        rpc("get_authoritative_match", match_arg, actor_b, status=403, code="42501")
        assert rpc("list_authoritative_matches", {}, actor_b) == []

        sql(f"select private.execute_authoritative_ai_turn('{match}',5)")
        state = rpc("get_authoritative_match", match_arg, second_device_a)
        assert state["version"] == 6 and state["seats"][1]["is_ai"]
        assert len(state["public_state"]["history"]) == 2
        page = rpc("list_authoritative_matches", {"p_limit": 1}, actor_a)
        assert page[0]["match_id"] == match and page[0]["version"] == 6
        cancel = {**match_arg, "p_action_id": str(uuid4()), "p_expected_version": 6}
        assert rpc("cancel_authoritative_match", cancel, actor_a)["active_seat"] is None

        sql(f"set local role amuslate_auth_admin_test; delete from auth.users where id='{guest}'")
        rpc("quit_authoritative_match", quit_request, actor_b, status=403, code="42501")
        assert rpc("get_my_account", {}, actor_b) is None
        assert rpc("find_player_by_username", {"p_username": guest_username}, actor_a) is None
    finally:
        sql(f"revoke execute on function {CLIENT_FUNCTIONS},{ACCOUNT_FUNCTIONS} from authenticated")

    rpc("list_authoritative_matches", {}, second_device_a, status=403, code="42501")
    print("AUTHORITATIVE_API_HTTP_PASSED: independent authenticated clients, raw RLS, AI, erasure and disabled grants")
    check_scoped_admin()
    check_device_pairing()
    check_owner_cloud_checkpoints()


if __name__ == "__main__":
    main()
