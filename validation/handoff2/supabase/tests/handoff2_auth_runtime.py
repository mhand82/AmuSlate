import json
from http.client import HTTPConnection, RemoteDisconnected
from http.server import BaseHTTPRequestHandler, HTTPServer
import os
import re
import secrets
import subprocess
import sys
import time
from threading import Thread
import uuid
from urllib.error import HTTPError
from urllib.request import Request, urlopen


def request(path, expected, *, data=None, bearer=None, method=None):
    headers = {"Content-Type": "application/json"}
    if bearer:
        headers["Authorization"] = f"Bearer {bearer}"
    body = None if data is None else json.dumps(data).encode()
    req = Request("http://127.0.0.1:3200" + path, body, headers, method=method)
    try:
        response = urlopen(req, timeout=5)
    except HTTPError as error:
        response = error
    with response:
        if response.status not in expected:
            raise AssertionError(f"{path}: expected {expected}, received {response.status}")
        result = response.read()
    return json.loads(result) if result else None


def delivered_code(address):
    mailbox = "http://127.0.0.1:3225/api/v1/"
    for _ in range(20):
        with urlopen(mailbox + "messages", timeout=3) as response:
            messages = json.load(response)["messages"]
        for message in messages or []:
            if not any(recipient["Address"] == address for recipient in message["To"]):
                continue
            with urlopen(mailbox + "message/" + message["ID"], timeout=3) as response:
                email = json.load(response)
            match = re.search(r"AmuSlate fixture code: ([0-9]{6,10})\b", email["HTML"])
            if match:
                return match[1]
        time.sleep(0.25)
    raise AssertionError("No numeric sign-in code arrived in the disposable inbox")


def test_issued_code_token_moves(token, player_id):
    # The receiving database is the local CI fixture with an auth.users shim.
    # The token itself is issued by disposable GoTrue in a separate local database.
    if os.environ.get("GITHUB_ACTIONS") != "true":
        return
    if os.environ.get("PGHOST") != "localhost" or os.environ.get("PGPASSWORD") != "test-only":
        raise AssertionError("Disposable PostgreSQL service configuration is missing")
    env = {**os.environ, "PGRST_JWT_SECRET": os.environ["GOTRUE_JWT_SECRET"]}
    player_id = str(uuid.UUID(player_id))
    match_id = str(uuid.uuid4())
    action_id = str(uuid.uuid4())
    sql = """
    begin;
    insert into auth.users(id) values (:'player_id');
    insert into public.profiles(id,display_name) values (:'player_id','Issued OTP player');
    insert into public.matches(id,game_id,creator_id,status)
    values (:'match_id','tic-tac-toe',:'player_id','active');
    insert into public.match_players(match_id,seat_index,user_id,status) values
      (:'match_id',0,:'player_id','active'),
      (:'match_id',1,'71000000-0000-0000-0000-000000000002','active');
    commit;
    """
    subprocess.run(
        ["psql", "-h", "127.0.0.1", "-p", "5432", "-U", "postgres", "-d", "postgres",
         "-v", "ON_ERROR_STOP=1", "-v", f"player_id={player_id}", "-v", f"match_id={match_id}"],
        input=sql, text=True, check=True, timeout=12, stdout=subprocess.DEVNULL,
    )
    container = "handoff2-issued-token-postgrest"
    subprocess.run(
        ["docker", "run", "--detach", "--name", container, "--network", "host",
         "-e", "PGRST_DB_URI=postgres://handoff2_authenticator:handoff2-fixture-only@127.0.0.1:5432/postgres",
         "-e", "PGRST_DB_SCHEMAS=public", "-e", "PGRST_DB_ANON_ROLE=anon",
         "-e", "PGRST_JWT_SECRET", "-e", "PGRST_JWT_AUD=authenticated",
         "-e", "PGRST_SERVER_HOST=127.0.0.1", "-e", "PGRST_SERVER_PORT=3101",
         "postgrest/postgrest:v16.7"],
        env=env, check=True, timeout=25, stdout=subprocess.DEVNULL,
    )
    try:
        payload = {
            "p_match_id": match_id, "p_action_id": action_id, "p_expected_version": 1,
            "p_public_state": {"board": "X--------"}, "p_next_active_seat": 1,
            "p_private_state": None,
        }
        for _ in range(20):
            try:
                with urlopen("http://127.0.0.1:3101/", timeout=2) as response:
                    if response.status == 200:
                        break
            except OSError:
                time.sleep(0.5)
        else:
            raise AssertionError("PostgREST did not start for issued-token checks")

        def move(board, expected):
            req = Request(
                "http://127.0.0.1:3101/rpc/submit_move",
                json.dumps({**payload, "p_public_state": {"board": board}}).encode(),
                headers={"Content-Type": "application/json", "Authorization": "Bearer " + token},
            )
            try:
                result = urlopen(req, timeout=5)
            except HTTPError as error:
                result = error
            with result:
                assert result.status == expected, (result.status, expected)
                return json.load(result)

        assert move("O--------", 400)["code"] == "22023"
        # A relay waits for the database to commit, then closes the downstream
        # socket before delivering the HTTP status or receipt to the client.
        upstream_status = []

        class DropReceipt(BaseHTTPRequestHandler):
            def do_POST(self):
                upstream = HTTPConnection("127.0.0.1", 3101, timeout=5)
                try:
                    body = self.rfile.read(int(self.headers["Content-Length"]))
                    upstream.request("POST", self.path, body, {
                        "Content-Type": "application/json",
                        "Authorization": self.headers["Authorization"],
                    })
                    response = upstream.getresponse()
                    response.read()
                    upstream_status.append(response.status)
                finally:
                    upstream.close()
                    self.close_connection = True

            def log_message(self, *_args):
                pass

        with HTTPServer(("127.0.0.1", 0), DropReceipt) as relay:
            relay.timeout = 6
            worker = Thread(target=relay.handle_request, daemon=True)
            worker.start()
            connection = HTTPConnection("127.0.0.1", relay.server_port, timeout=7)
            try:
                connection.request("POST", "/rest/v1/rpc/submit_move", json.dumps(payload).encode(), {
                    "Content-Type": "application/json",
                    "Authorization": "Bearer " + token,
                })
                try:
                    connection.getresponse()
                except RemoteDisconnected:
                    pass
                else:
                    raise AssertionError("Receipt was delivered to the client")
            finally:
                connection.close()
                worker.join(timeout=7)
            assert not worker.is_alive() and upstream_status == [200], upstream_status

        def saved_match():
            req = Request(f"http://127.0.0.1:3101/matches?id=eq.{match_id}&select=version,public_state",
                          headers={"Authorization": "Bearer " + token})
            with urlopen(req, timeout=5) as response:
                rows = json.load(response)
            assert len(rows) == 1
            return rows[0]

        expected_state = {"version": 2, "public_state": {"board": "X--------"}}
        assert saved_match() == expected_state

        receipt = move("X--------", 200)
        assert receipt["match_id"] == match_id and receipt["action_id"] == action_id
        assert receipt["version"] == 2 and receipt["active_seat"] == 1
        assert move("X--------", 200) == receipt
        assert saved_match() == expected_state
        print("H2_DISPOSABLE_OTP_TO_POSTGREST_MOVE_PASS")
        print("H2_POSTGREST_LOST_RECEIPT_RECOVERY_PASS")
    finally:
        subprocess.run(["docker", "rm", "-f", container], check=True, timeout=10,
                       stdout=subprocess.DEVNULL)


def main():
    login = {
        "email": f"{secrets.token_hex(8)}@example.com",
        "password": secrets.token_urlsafe(24),
    }
    request("/signup", {200}, data=login)
    first = request("/token?grant_type=password", {200}, data=login)
    second = request("/token?grant_type=password", {200}, data=login)
    access = first["access_token"]
    print(f"Disposable Auth access token length: {len(access)} bytes", flush=True)
    user = request("/user", {200}, bearer=access)
    assert first["user"]["id"] == second["user"]["id"] == user["id"]
    assert user["is_anonymous"] is False
    subprocess.run(
        [sys.argv[1], "--issued-player"],
        input=f"{access}\n{json.dumps(user)}\n{user['id']}\n",
        text=True,
        check=True,
    )

    request("/user", {401, 403}, bearer="invalid")
    request("/logout?scope=local", {204}, bearer=access, method="POST")
    request(
        "/token?grant_type=refresh_token",
        {400, 401, 403},
        data={"refresh_token": first["refresh_token"]},
    )
    sibling = request(
        "/token?grant_type=refresh_token",
        {200},
        data={"refresh_token": second["refresh_token"]},
    )
    assert sibling["user"]["id"] == user["id"]
    print("H2_DISPOSABLE_AUTH_LOCAL_LOGOUT_PASS")

    request("/otp", {200}, data={"email": login["email"], "create_user": False})
    code = {"type": "email", "email": login["email"], "token": delivered_code(login["email"])}
    exchanged = request("/verify", {200}, data=code)
    otp_access = exchanged["access_token"]
    otp_user = request("/user", {200}, bearer=otp_access)
    assert otp_user["id"] == user["id"]
    request("/verify", {400, 401, 403, 422}, data=code)
    subprocess.run(
        [sys.argv[1], "--issued-player"],
        input=f"{otp_access}\n{json.dumps(otp_user)}\n{otp_user['id']}\n{json.dumps(exchanged)}\n",
        text=True,
        check=True,
    )
    print("H2_DISPOSABLE_AUTH_EMAIL_DELIVERY_PASS")
    test_issued_code_token_moves(otp_access, otp_user["id"])


if __name__ == "__main__":
    main()
