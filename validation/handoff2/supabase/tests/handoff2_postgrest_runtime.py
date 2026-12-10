"""Exercise the Handoff 2 HTTP contract on the disposable local PostgREST."""

import base64
from concurrent.futures import ThreadPoolExecutor
import hashlib
import hmac
import json
import os
import time
from urllib.error import HTTPError
from urllib.request import Request, urlopen


BASE = "http://127.0.0.1:3100"
OWNER = "71000000-0000-0000-0000-000000000001"
RECIPIENT = "71000000-0000-0000-0000-000000000002"
OUTSIDER = "71000000-0000-0000-0000-000000000003"
MATCH = "72000000-0000-0000-0000-000000000001"
DEVICE = "73000000-0000-0000-0000-000000000001"
ACTION = "74000000-0000-0000-0000-000000000001"
TIC_TAC_TOE_MATCH = "72000000-0000-0000-0000-000000000002"
TIC_TAC_TOE_DRAW = "72000000-0000-0000-0000-000000000003"
SECRET = os.environ["PGRST_JWT_SECRET"].encode()


def encode(segment):
    return base64.urlsafe_b64encode(segment).rstrip(b"=")


def bearer(account, lifetime=300, audience="authenticated", secret=SECRET):
    claims = {
        "sub": account,
        "role": "authenticated",
        "aud": audience,
        "exp": int(time.time()) + lifetime,
    }
    message = encode(b'{"alg":"HS256","typ":"JWT"}') + b"." + encode(json.dumps(claims).encode())
    return (message + b"." + encode(hmac.digest(secret, message, hashlib.sha256))).decode()


def request(path, token=None, payload=None):
    headers = {"Accept": "application/json"}
    if token:
        headers["Authorization"] = "Bearer " + token
    body = None
    if payload is not None:
        headers["Content-Type"] = "application/json"
        body = json.dumps(payload).encode()
    try:
        response = urlopen(Request(BASE + path, body, headers), timeout=8)
    except HTTPError as error:
        response = error
    with response:
        data = response.read()
        return response.status, json.loads(data) if data else None


def rpc(name, token, args):
    return request("/rpc/" + name, token, args)


def expect(result, status, code=None):
    actual, body = result
    assert actual == status, f"Expected HTTP {status}, received {actual}"
    if code is not None:
        assert body.get("code") == code, f"Expected database code {code}, received {body.get('code')}"
    return body


def test_moves(owner, recipient, outsider):
    move = {
        "p_match_id": MATCH,
        "p_action_id": ACTION,
        "p_expected_version": 1,
        "p_public_state": {"turn": 2},
        "p_next_active_seat": 1,
        "p_private_state": {"hand": [3, 7]},
    }
    expect(rpc("submit_move", bearer(OWNER, secret=b"x" * 32), move), 401)
    expect(rpc("submit_move", bearer(OWNER, lifetime=-300), move), 401)
    expect(rpc("submit_move", bearer(OWNER, audience="other"), move), 401)
    status, _ = rpc("submit_move", None, move)
    assert status in (401, 403, 404), f"Unexpected anonymous result HTTP {status}"
    expect(rpc("submit_move", outsider, move), 403, "42501")

    with ThreadPoolExecutor(max_workers=4) as clients:
        receipts = list(clients.map(lambda _: expect(rpc("submit_move", owner, move), 200), range(4)))
    assert all(receipt == receipts[0] for receipt in receipts)
    assert receipts[0]["version"] == 2 and receipts[0]["action_id"] == ACTION
    private_path = "/match_private_states?select=user_id,private_state&match_id=eq." + MATCH
    assert expect(request(private_path, owner), 200) == [{
        "user_id": OWNER, "private_state": move["p_private_state"],
    }]
    assert expect(request(private_path, recipient), 200) == []
    assert expect(request(private_path, outsider), 200) == []

    expect(rpc("submit_move", owner, {**move, "p_public_state": {"turn": 99}}), 400, "22023")
    next_action = "74000000-0000-0000-0000-000000000002"
    expect(rpc("submit_move", owner, {**move, "p_action_id": next_action}), 500, "40001")
    reply = expect(rpc("submit_move", recipient, {
        **move, "p_action_id": next_action, "p_expected_version": 2, "p_next_active_seat": 0,
    }), 200)
    assert reply["version"] == 3
    print("H2_POSTGREST_JWT_AND_RECEIPTS_PASS")


def test_devices(owner, recipient, outsider):
    args = {"p_hardware_uid": "http-fixture-board", "p_claim_code": "http-claim-fixture-code"}
    claimed = expect(rpc("claim_device", owner, args), 200)
    assert claimed["device_id"] == DEVICE and len(claimed["device_token"]) == 64
    expect(rpc("set_device_location_tracking", claimed["device_token"], {
        "p_device_id": DEVICE, "p_enabled": True,
    }), 401)
    expect(rpc("claim_device", owner, args), 403, "42501")
    expect(rpc("recover_device_claim", outsider, args), 403, "42501")
    expect(rpc("recover_device_claim", owner, {**args, "p_claim_code": "z" * 64}), 403, "42501")
    recovered = expect(rpc("recover_device_claim", owner, args), 200)
    assert recovered["device_id"] == DEVICE and recovered["device_token"] != claimed["device_token"]
    claimed = recovered
    consent = {"p_device_id": DEVICE, "p_enabled": True}
    expect(rpc("set_device_location_tracking", outsider, consent), 403, "42501")
    expect(rpc("set_device_location_tracking", owner, consent), 204)
    expect(rpc("set_device_location_tracking", owner, {**consent, "p_enabled": False}), 204)

    next_code = "c" * 64
    transfer = {
        "p_device_id": DEVICE, "p_recipient_id": RECIPIENT, "p_claim_code": next_code,
    }
    prepared = expect(rpc("prepare_device_transfer", owner, transfer), 200)
    assert prepared["device_id"] == DEVICE and prepared["transfer_expires_at"]
    expect(rpc("claim_device", outsider, {**args, "p_claim_code": next_code}), 403, "42501")
    renewed = expect(rpc("claim_device", recipient, {**args, "p_claim_code": next_code}), 200)
    assert renewed["device_id"] == DEVICE and renewed["device_token"] != claimed["device_token"]
    expect(rpc("set_device_location_tracking", recipient, consent), 204)
    assert expect(rpc("prepare_device_transfer", owner, transfer), 200) == prepared
    expect(rpc("prepare_device_transfer", owner, {**transfer, "p_claim_code": "d" * 64}), 403, "42501")
    expect(rpc("prepare_device_transfer", outsider, transfer), 403, "42501")
    device_path = "/devices?select=id,location_tracking_enabled&id=eq." + DEVICE
    assert expect(request(device_path, owner), 200) == []
    assert expect(request(device_path, recipient), 200) == [{
        "id": DEVICE, "location_tracking_enabled": True,
    }]
    expect(rpc("revoke_device_credential", owner, {"p_device_id": DEVICE}), 403, "42501")
    assert expect(rpc("revoke_device_credential", recipient, {"p_device_id": DEVICE}), 200) == {
        "device_id": DEVICE, "revoked": True,
    }
    expect(rpc("recover_device_claim", recipient, {**args, "p_claim_code": next_code}), 403, "42501")
    print("H2_POSTGREST_DEVICE_LIFECYCLE_PASS")


def test_tic_tac_toe_moves(owner, recipient, outsider):
    def play(token, version, board, next_seat, action=710, status=200, code=None,
             match_id=TIC_TAC_TOE_MATCH):
        return expect(rpc("submit_move", token, {
            "p_match_id": match_id,
            "p_action_id": f"75000000-0000-0000-0000-{action:012d}",
            "p_expected_version": version,
            "p_public_state": {"board": board},
            "p_next_active_seat": next_seat,
            "p_private_state": None,
        }), status, code)

    play(outsider, 1, "X--------", 1, status=403, code="42501")
    play(owner, 1, "O--------", 1, status=400, code="22023")
    play(owner, 1, "XX-------", 1, status=400, code="22023")
    play(owner, 1, "X--------", 0, status=400, code="22023")
    first = play(owner, 1, "X--------", 1)
    assert first["version"] == 2 and first["active_seat"] == 1
    play(owner, 2, "X--O-----", 0, 719, 403, "42501")
    play(owner, 1, "-X-------", 1, status=400, code="22023")
    play(recipient, 2, "O--------", 0, 711, 400, "22023")
    assert play(recipient, 2, "X--O-----", 0, 711)["version"] == 3
    assert play(owner, 1, "X--------", 1) == first
    play(owner, 1, "XX-O-----", 1, 712, 500, "40001")
    assert play(owner, 3, "XX-O-----", 1, 712)["version"] == 4
    assert play(recipient, 4, "XX-OO----", 0, 713)["version"] == 5
    winner = play(owner, 5, "XXXOO----", 1, 714)
    assert winner["version"] == 6
    assert play(owner, 5, "XXXOO----", 1, 714) == winner
    play(recipient, 6, "XXXOOO---", 0, 715, 400, "22023")

    path = f"/matches?select=version,status,public_state&id=eq.{TIC_TAC_TOE_MATCH}"
    assert expect(request(path, owner), 200) == [
        {"version": 6, "status": "completed", "public_state": {"board": "XXXOO----"}},
    ]
    assert expect(request(path, recipient), 200) == expect(request(path, owner), 200)
    assert expect(request(path, outsider), 200) == []
    print("H2_POSTGREST_TWO_ACCOUNT_TURNS_PASS")
    print("H2_POSTGREST_TIC_TAC_TOE_RULES_PASS")

    draw_boards = ("X--------", "XO-------", "XOX------", "XOX-O----",
                   "XOXXO----", "XOXXOO---", "XOXXOO-X-", "XOXXOOOX-", "XOXXOOOXX")
    draw_path = f"/matches?select=version,status,public_state&id=eq.{TIC_TAC_TOE_DRAW}"
    for turn, board in enumerate(draw_boards, 1):
        token = owner if turn % 2 else recipient
        receipt = play(token, turn, board, turn % 2, 720 + turn, match_id=TIC_TAC_TOE_DRAW)
        assert receipt["version"] == turn + 1
        assert expect(request(draw_path, owner), 200) == [{
            "version": turn + 1,
            "status": "completed" if turn == 9 else "active",
            "public_state": {"board": board},
        }]
    assert play(owner, 9, draw_boards[-1], 1, 729, match_id=TIC_TAC_TOE_DRAW) == receipt
    play(recipient, 10, draw_boards[-1], 0, 730, 400, "22023", match_id=TIC_TAC_TOE_DRAW)
    print("H2_POSTGREST_TIC_TAC_TOE_COMPLETION_PASS")


if __name__ == "__main__":
    tokens = bearer(OWNER), bearer(RECIPIENT), bearer(OUTSIDER)
    test_moves(*tokens)
    test_devices(*tokens)
    test_tic_tac_toe_moves(*tokens)
