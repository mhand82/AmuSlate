"""One Chromium player and one firmware-format HTTP player share a disposable SQL match."""
from datetime import datetime, timezone
import hashlib
import secrets
import json
import os
import shutil
import sys
import traceback
import subprocess
from tempfile import TemporaryDirectory
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread
from unittest.mock import patch
from urllib.error import HTTPError
from urllib.request import Request, urlopen
from uuid import uuid4

from playwright.sync_api import expect, sync_playwright

from console_tls import console_tls

sys.path.insert(0, str(Path("reference/supabase/tests").resolve()))
from authoritative_api_http import (ACCOUNT_FUNCTIONS, CLIENT_FUNCTIONS, request, rpc,
                                    sql, token, wait_for_postgrest)


def auth_request(path, payload, bearer=None):
    headers = {"Content-Type": "application/json"}
    if bearer:
        headers["Authorization"] = "Bearer " + bearer
    req = Request("http://127.0.0.1:9999/" + path, data=json.dumps(payload).encode(), headers=headers)
    try:
        with urlopen(req, timeout=10) as res:
            return res.status, res.read()
    except HTTPError as error:
        return error.code, error.read()


def account(email):
    code, raw = auth_request("signup", {"email": email, "password": "fixture-password"})
    assert code == 200, code
    data = json.loads(raw)
    return data["user"]["id"], data["access_token"]


def main():
    assert os.environ["AMUSLATE_TEST_POSTGREST_URL"] == "http://127.0.0.1:3106"
    wait_for_postgrest()
    second, console = account("two@example.test")
    _, other = account("third@example.test")
    sql(f"insert into public.profiles(id,display_name) values ('{second}','Two'); "
        "insert into public.games(id,title,category,min_players,max_players,supported_modes) "
        "values('connect_four','Connect Four','grid_strategy',2,2,array['online']) on conflict do nothing; "
        f"grant execute on function {CLIENT_FUNCTIONS},{ACCOUNT_FUNCTIONS} to authenticated")

    handler = partial(SimpleHTTPRequestHandler, directory="web-portal/dist")
    binary = Path(os.environ["RUNNER_TEMP"]) / "amuslate-host-match"
    with (console_tls(binary) as console_env, ThreadingHTTPServer(("127.0.0.1", 0), handler) as server, sync_playwright() as pw,
          subprocess.Popen([binary, "--device"], stdin=subprocess.PIPE,
                           stdout=subprocess.PIPE, text=True, env=console_env) as device_process):
        def device_command(operation, **fields):
            device_process.stdin.write(json.dumps({"operation":operation, **fields}) + "\n")
            device_process.stdin.flush()
            return json.loads(device_process.stdout.readline())

        Thread(target=server.serve_forever, daemon=True).start()
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        context = browser.new_context(viewport={"width": 390, "height": 844})
        page = context.new_page()
        errors = []
        commands = []
        withheld_moves = []
        message_sends = []
        lose_response = {"get_my_account", "get_my_recovery_controls", "get_my_catalog_controls"}
        expire_request = set()
        renewed_accounts = []
        tab_grants = {}
        interrupt_logout = set()
        lose_request = set()
        page.on("pageerror", lambda error: errors.append(str(error)))

        def service(route):
            req = route.request
            path = req.url.removeprefix("https://fixture.invalid")
            if path.startswith("/auth/v1/"):
                code, raw = auth_request(path.removeprefix("/auth/v1/"), req.post_data_json,
                                         req.headers.get("authorization", "").removeprefix("Bearer "))
                if code == 200 and ("grant_type=" in path or path.endswith("/signup")):
                    tab_grants[req.frame.page] = json.loads(raw)["access_token"]
                if req.frame.page in interrupt_logout and path.startswith("/auth/v1/logout") and code in (200,204):
                    interrupt_logout.remove(req.frame.page)
                    route.abort("failed")
                    return
                if path.endswith("grant_type=refresh_token") and code == 200:
                    renewed_accounts.append(json.loads(raw)["user"]["id"])
                route.fulfill(status=code, body=raw, content_type="application/json")
                return
            assert path.startswith("/rest/v1/rpc/")
            bearer = req.headers["authorization"].removeprefix("Bearer ")
            if path.endswith("/send_human_match_message"):
                message_sends.append(req.post_data_json)
            method = path.rsplit("/", 1)[-1]
            if method in expire_request:
                expire_request.remove(method)
                # Isolated server rejects a genuinely expired signed token. The browser
                # retains its original GoTrue refresh token for this account.
                with patch("authoritative_api_http.time.time", return_value=1000):
                    expired = token(first)
                code, body = request(path.removeprefix("/rest/v1"), req.post_data_json, expired)
                assert code == 401
                route.fulfill(status=code, body=json.dumps(body), content_type="application/json")
                return
            if method in lose_request:
                lose_request.remove(method)
                if method == "apply_authoritative_command":
                    withheld_moves.append(req.post_data_json)
                route.abort("failed")
                return
            code, body = request(path.removeprefix("/rest/v1"), req.post_data_json, bearer)
            if method in lose_response and code == 200:
                lose_response.remove(method)
                route.abort("failed")
                return
            if code >= 400:
                print("Browser RPC", path, code, body.get("code"), flush=True)
            if path.endswith("/apply_authoritative_command"):
                commands.append(req.post_data_json)
                if len(commands) == 1 and code == 200:
                    route.abort("failed")  # Server committed. Browser missed its acknowledgement.
                    return
            route.fulfill(status=code, content_type="application/json", body=json.dumps(body))

        page.route("https://fixture.invalid/**", service)
        page.goto(f"http://127.0.0.1:{server.server_port}/matches.html")

        def login(tab=page):
            tab.get_by_label("Email", exact=True).fill("one@example.test")
            tab.get_by_label("Password").fill("fixture-password")
            tab.get_by_role("button", name="Sign in", exact=True).click()
            expect(tab.get_by_role("button", name="Connect Four · active", exact=False).first).to_be_visible()

        page.get_by_label("Email", exact=True).fill("one@example.test")
        page.get_by_label("Password").fill("fixture-password")
        page.get_by_role("button", name="Create account").click()
        expect(page.get_by_role("status")).to_contain_text("No Connect Four matches")
        expect(page.locator("#device-controls")).to_contain_text("Console settings are unavailable")
        expect(page.locator("#owner-catalog")).to_be_hidden()
        expect(page.get_by_role("button", name="Save profile")).to_be_hidden()
        page.get_by_role("button", name="Refresh player profile").click()
        expect(page.get_by_role("status")).to_have_text("Player profile reloaded.")
        page.get_by_label("First name", exact=True).fill("Robin")
        page.get_by_label("Last name").fill("Vale")
        page.get_by_label("Username", exact=True).fill("online_robin")
        page.get_by_role("button", name="Save profile").click()
        expect(page.get_by_role("status")).to_have_text("Profile saved.")
        code, raw = auth_request("token?grant_type=password", {"email": "one@example.test", "password": "fixture-password"})
        assert code == 200
        player = json.loads(raw)["access_token"]
        first = json.loads(raw)["user"]["id"]
        # Seed the provisioning key only. The compiled device generates its own pairing
        # attempt and check-in credential and reaches the real handlers through loopback.
        device = sql("insert into public.devices(hardware_uid,friendly_name) "
                     "values('preview-device','Unpaired console') returning id")
        setup_key = secrets.token_hex(32)
        def digest(value):
            return hashlib.sha256(value.encode()).hexdigest()
        sql(f"insert into private.device_pairing_enrollments values ('{device}',"
            f"'{digest(setup_key)}',now()+interval '1 hour')")
        interrupted = device_command("begin", uid="preview-device", setupKey=setup_key, loseResponse=True)
        assert interrupted["retry"]
        attempt_id = sql(f"select attempt_id from private.device_pairing_attempts where device_id='{device}'")
        opened = device_command("retryBegin")
        assert sql(f"select attempt_id from private.device_pairing_attempts where device_id='{device}'") == attempt_id
        assert opened["pending"] and opened["device"] == device
        pending = device_command("poll")
        assert pending["pending"] and pending["code"] == opened["code"]
        page.get_by_text("Pair a console", exact=True).click()
        page.get_by_label("Console ID").fill("preview-device")
        page.get_by_label("Pairing code").fill(opened["code"])
        page.get_by_label("Console name (optional)").fill("Kitchen console")
        lose_response.add("confirm_device_pairing")
        page.get_by_role("button", name="Pair console", exact=True).click()
        expect(page.get_by_role("status")).to_have_text("Console paired.")
        expect(page.get_by_role("group", name="Kitchen console")).to_contain_text("Recovery location off.")
        rpc("confirm_device_pairing", {"p_hardware_uid":"preview-device", "p_display_code":opened["code"]},
            console, status=403, code="42501")
        assert sql(f"select count(*) from public.device_audit_events where device_id='{device}' and action='claimed'") == "1"
        assert device_command("poll", loseResponse=True)["retry"]
        paired = device_command("poll")
        assert paired["paired"] and paired["device"] == device and "code" not in paired

        def heartbeat(authorized):
            report = device_command("heartbeat")
            assert report["accepted"] and report["scanAuthorized"] is authorized
            controls = rpc("get_my_recovery_controls", {}, player)[0]
            assert str(report["version"]) == controls["version"]
            return report["version"]

        heartbeat(False)
        assert rpc("get_my_catalog_controls", {}, player) is None
        edit_catalog = {"p_game_id": "connect_four", "p_active": False}
        rpc("set_catalog_game_active", edit_catalog, player, status=403, code="42501")
        sql(f"insert into private.preview_site_owner(account_id) values ('{first}'); "
            f"update public.profiles set role='admin' where id='{second}'")
        rpc("set_catalog_game_active", edit_catalog, console, status=403, code="42501")
        assert rpc("get_my_recovery_controls", {}, console) == []
        def recovery_version():
            return rpc("get_my_recovery_controls", {}, player)[0]["version"]

        edit_device = {"p_device_id": device, "p_expected_version": recovery_version()}
        rpc("change_my_recovery_control", {**edit_device, "p_action": "enable"}, console, status=403, code="42501")
        rpc("change_my_recovery_control", {**edit_device, "p_action": "lost"}, player, status=400, code="23514")
        page.get_by_role("button", name="Refresh consoles").click()
        kitchen = page.get_by_role("group", name="Kitchen console")
        kitchen.get_by_role("button", name="Allow recovery location").click()
        expect(kitchen).to_contain_text("Recovery location enabled.")
        consent_version = heartbeat(False)
        observation = datetime.now(timezone.utc).isoformat()
        def finish_scan(**extra):
            return device_command("finishEmptyScan", observedAt=observation, **extra)
        assert finish_scan() == {"sent":False}
        once = kitchen.get_by_role("button", name="Request location on next wake")
        once.click()
        expect(kitchen.get_by_role("button", name="Cancel location request")).to_be_visible()
        old_wake = heartbeat(True)
        kitchen.get_by_role("button", name="Cancel location request").click()
        expect(once).to_be_enabled()
        once.click()
        expect(kitchen.get_by_role("button", name="Cancel location request")).to_be_visible()
        # The old wake completes after cancellation and a fresh one-shot request.
        assert finish_scan()["accepted"]
        controls = rpc("get_my_recovery_controls", {}, player)[0]
        assert controls["requested"] and int(controls["version"]) > old_wake
        new_wake = heartbeat(True)
        assert finish_scan(loseResponse=True)["retry"]
        current = rpc("get_my_recovery_controls", {}, player)[0]
        assert not current["requested"] and int(current["version"]) > new_wake
        assert finish_scan()["accepted"]
        assert rpc("get_my_recovery_controls", {}, player)[0] == current
        assert finish_scan() == {"sent":False}
        heartbeat(False)
        page.get_by_role("button", name="Refresh consoles").click()
        expect(once).to_be_enabled()
        kitchen.get_by_role("button", name="Mark lost").click()
        expect(kitchen).to_contain_text("Location requested for the next wake.")
        assert heartbeat(True) > consent_version
        kitchen.get_by_role("button", name="Mark found").click()
        expect(kitchen).not_to_contain_text("Location requested for the next wake.")
        heartbeat(False)
        kitchen.get_by_role("button", name="Request location on next wake").click()
        cancel = kitchen.get_by_role("button", name="Cancel location request")
        expect(cancel).to_be_visible()
        # The same owner in another session marks this console lost before this tab cancels its one-shot.
        once_version = str(heartbeat(True))
        rpc("change_my_recovery_control", {**edit_device, "p_expected_version": once_version,
                                          "p_action":"lost"}, player)
        cancel.click()
        expect(page.get_by_role("status")).to_have_text("Console settings reloaded. Review their current state.")
        expect(kitchen.get_by_role("button", name="Mark found")).to_be_visible()
        assert rpc("get_my_recovery_controls", {}, player)[0]["lost"] is True
        rpc("change_my_recovery_control", {**edit_device, "p_action":"found",
                                          "p_expected_version": once_version}, player, status=409, code="PT409")
        kitchen.get_by_role("button", name="Turn off recovery location").click()
        expect(kitchen).to_contain_text("Recovery location off.")
        disabled_version = heartbeat(False)
        expect(kitchen).to_contain_text("Marked lost.")
        assert sql(f"select count(*) from public.device_checkins where device_id='{device}' and "
                   "(wifi_aps <> '[]'::jsonb or nearby_units is not null or resolved_location is not null)") == "0"
        assert rpc("get_my_recovery_controls", {}, player) == [
            {"id": device, "name": "Kitchen console", "consent": False, "lost": True, "requested": False,
             "version": str(disabled_version)}]
        lose_request.add("set_catalog_game_active")
        page.get_by_role("button", name="Close Connect Four to new matches").click()
        expect(page.get_by_role("status")).to_have_text("Connect Four is open to new matches.")
        lose_response.add("set_catalog_game_active")
        page.get_by_role("button", name="Close Connect Four to new matches").click()
        expect(page.get_by_role("button", name="Open Connect Four to new matches")).to_be_visible()
        assert not next(row for row in rpc("get_my_catalog_controls", {}, player) if row["id"] == "connect_four")["active"]
        page.get_by_role("button", name="Open Connect Four to new matches").click()
        expect(page.get_by_role("button", name="Close Connect Four to new matches")).to_be_visible()
        rpc("register_player_account", {"p_first_name": "Robin", "p_last_name": "Moss",
            "p_username": "console_river"}, console)
        rpc("set_my_human_game_alert", {"p_event":"invitation","p_channel":"email","p_enabled":True}, player)
        unwanted = rpc("create_match", {"p_action_id":str(uuid4()), "p_game_id":"connect_four",
                       "p_game_mode":"online", "p_invited_users":[first]}, console)["match_id"]
        invitation = {"p_match_id":unwanted}
        for unauthorized in (console, other):
            rpc("decline_connect_four_invitation", invitation, unauthorized, status=403, code="42501")
        page.get_by_role("button", name="Refresh matches").click()
        expect(page.get_by_label("Pending matches")).to_contain_text("Invitation from console_river")
        decline = page.get_by_role("button", name="Decline invitation")
        page.once("dialog", lambda dialog: dialog.dismiss())
        decline.click()
        expect(decline).to_be_visible()
        lose_response.add("decline_connect_four_invitation")
        page.once("dialog", lambda dialog: dialog.accept())
        decline.click()
        expect(page.get_by_role("status")).to_contain_text("Review your updated matches.")
        expect(decline).to_have_count(0)
        assert rpc("decline_connect_four_invitation", invitation, player) is True
        rpc("accept_match_invitation", invitation, player, status=500, code="55000")
        assert rpc("list_my_connect_four_lobbies", {}, console) == []
        assert sql(f"select count(*) from private.human_game_alert_events where match_id='{unwanted}'") == "0"
        rpc("set_my_human_game_alert", {"p_event":"invitation","p_channel":"email","p_enabled":False}, player)
        assert rpc("get_my_human_game_alerts", {}, player) == []
        turn_email = page.get_by_role("group", name="Your turn").get_by_label("Email")
        lose_response.add("set_my_human_game_alert")
        turn_email.check()
        expect(page.get_by_role("status")).to_have_text("Your turn preference reloaded from your account.")
        expect(turn_email).to_be_checked()
        assert rpc("get_my_human_game_alerts", {}, player) == [{"event": "your_turn", "channel": "email"}]
        assert rpc("get_my_human_game_alerts", {}, console) == []
        for event, channel in (("invitation", "sms"), ("message", "email")):
            assert rpc("set_my_human_game_alert", {"p_event": event, "p_channel": channel, "p_enabled": True}, console)
        # An outgoing unaccepted invitation can be withdrawn only by its creator.
        to_withdraw = rpc("create_match", {"p_action_id":str(uuid4()), "p_game_id":"connect_four",
                          "p_game_mode":"online", "p_invited_users":[second]}, player)["match_id"]
        withdrawn_args = {"p_match_id":to_withdraw}
        for bearer in (console, other):
            rpc("withdraw_connect_four_invitation", withdrawn_args, bearer, status=403, code="42501")
        page.get_by_role("button", name="Refresh matches").click()
        withdraw = page.get_by_role("button", name="Withdraw invitation")
        page.once("dialog", lambda dialog: dialog.dismiss())
        withdraw.click()
        expect(withdraw).to_be_visible()
        lose_response.add("withdraw_connect_four_invitation")
        page.once("dialog", lambda dialog: dialog.accept())
        withdraw.click()
        expect(page.get_by_role("status")).to_contain_text("Review your updated matches.")
        expect(withdraw).to_have_count(0)
        assert rpc("withdraw_connect_four_invitation", withdrawn_args, player) is True
        assert rpc("list_my_connect_four_lobbies", {}, console) == []
        assert sql(f"select count(*) from private.human_game_alert_events where match_id='{to_withdraw}'") == "0"
        page.get_by_label("Opponent’s username").fill("console_river")
        page.get_by_role("button", name="Invite to Connect Four").click()
        expect(page.get_by_label("Pending matches")).to_contain_text("Waiting for the other player")
        expect(page.get_by_label("Pending matches")).to_contain_text("Invitation to console_river")
        invited = rpc("list_my_connect_four_lobbies", {}, console)
        assert len(invited) == 1 and invited[0]["seat_status"] == "invited"
        assert rpc("list_my_connect_four_lobbies", {}, other) == []
        match = invited[0]["match_id"]
        args = {"p_match_id": match}
        assert sql(f"select count(*) from private.human_game_alert_events where match_id='{match}' "
                   f"and account_id='{second}' and event_type='invitation' and channel='sms'") == "1"
        alert_count = (f"select count(*) from private.human_game_alert_events where match_id='{match}' "
                       f"and account_id='{second}' and event_type='invitation'")
        rpc("set_my_human_game_alert", {"p_event":"invitation","p_channel":"email","p_enabled":True}, console)
        # A later opt-in does not add a duplicate for an invitation already staged by SMS.
        assert sql(alert_count) == "1"
        acceptance = rpc("accept_match_invitation", args, console)
        assert rpc("accept_match_invitation", args, console) == acceptance
        assert sql(alert_count) == "0"
        # Browser still shows the pre-acceptance action. The server keeps the accepted seats.
        page.once("dialog", lambda dialog: dialog.accept())
        withdraw.click()
        expect(page.get_by_role("status")).to_have_text("Invitation changed. Review your updated matches.")
        expect(withdraw).to_have_count(0)
        expect(page.get_by_role("button", name="Start match")).to_be_visible()
        preferences = rpc("get_my_human_game_alerts", {}, console)
        assert {"event":"invitation","channel":"sms"} in preferences
        assert {"event":"invitation","channel":"email"} in preferences
        stale_start = {**args, "p_action_id": str(uuid4()), "p_expected_version": 1}
        rpc("start_authoritative_match", stale_start, player, status=409, code="40001")
        page.get_by_role("button", name="Refresh matches").click()
        page.get_by_role("button", name="Start match").click()
        expect(page.get_by_role("button", name="Connect Four · active", exact=False)).to_be_visible()
        rpc("get_authoritative_match", args, other, status=403, code="42501")
        # A guest can reach the local library even with a real member match on the server.
        # Knowing the match and console identifiers grants no private reads or writes.
        guest_context = browser.new_context(viewport={"width":320,"height":700})
        guest = guest_context.new_page()
        origin = f"http://127.0.0.1:{server.server_port}"
        guest.goto(origin + "/player.html")
        expect(guest.get_by_role("heading", name="Game library")).to_be_visible()
        guest.get_by_role("link", name="Online matches and account").click()
        expect(guest.get_by_role("button", name="Sign in", exact=True)).to_be_visible()
        expect(guest.locator("#member")).to_be_hidden()
        guest_context.close()
        before = rpc("get_authoritative_match", args, player)
        for endpoint, payload in (
            ("get_authoritative_match", args),
            ("apply_authoritative_command", {**args, "p_action_id":str(uuid4()),
                "p_expected_version":before["version"], "p_command":{"column":0}}),
            ("read_my_match_messages", args),
            ("send_human_match_message", {**args, "p_message_id":str(uuid4()), "p_body":"Guest message"}),
            ("withdraw_connect_four_invitation", args),
            ("get_my_account", {}),
            ("get_my_human_game_alerts", {}),
            ("set_my_human_game_alert", {"p_event":"message","p_channel":"sms","p_enabled":True}),
            ("get_my_recovery_controls", {}),
            ("change_my_recovery_control", {**edit_device,"p_action":"enable"}),
            ("get_my_catalog_controls", {}),
            ("set_catalog_game_active", edit_catalog),
        ):
            rpc(endpoint, payload, status=401, code="42501")
        assert rpc("get_authoritative_match", args, player) == before
        assert rpc("read_my_match_messages", args, player) == []
        assert rpc("get_my_recovery_controls", {}, player)[0]["consent"] is False
        page.get_by_role("button", name="Refresh matches").click()
        lose_response.add("list_my_connect_four_lobbies")
        page.get_by_role("button", name="Refresh matches").click()
        expect(page.get_by_role("status")).to_have_text("Match list updated. Pending matches are unavailable.")
        expect(page.locator("#lobby-warning")).to_be_visible()
        assert rpc("get_my_account", {}, player)["username"] == "online_robin"
        entry = page.get_by_role("button", name="Connect Four · active", exact=False)
        entry.focus()
        entry.press("Enter")
        first_column = page.get_by_role("button", name="Column 1, empty")
        expect(first_column).to_be_focused()
        for width in (320, 360, 390):
            page.set_viewport_size({"width":width, "height":844})
            assert first_column.bounding_box()["width"] >= 44
            assert page.get_by_role("button", name="Leave match").bounding_box()["height"] >= 44
            assert page.locator("#online-board").evaluate(
                "board => board.getBoundingClientRect().left >= 0 && board.getBoundingClientRect().right <= innerWidth")

        lose_request.add("send_human_match_message")
        page.get_by_label("Message", exact=True).fill("Ready to play?")
        page.get_by_role("button", name="Send", exact=True).click()
        expect(page.get_by_role("status")).to_contain_text("Could not confirm")
        page.reload()
        login()
        page.get_by_role("button", name="Connect Four · active", exact=False).click()
        expect(page.get_by_label("Match messages")).to_be_empty()
        lose_response.add("send_human_match_message")
        page.get_by_label("Message", exact=True).fill("Ready to play?")
        page.get_by_role("button", name="Send", exact=True).click()
        expect(page.get_by_role("status")).to_contain_text("Could not confirm")
        page.reload()
        login()
        page.get_by_role("button", name="Connect Four · active", exact=False).click()
        expect(page.get_by_role("status")).to_have_text("Your last message was delivered.")
        expect(page.get_by_label("Match messages")).to_have_text("You · Ready to play?")
        expect(page.get_by_label("Message", exact=True)).to_have_value("")
        assert len(message_sends) == 2 and message_sends[0] == message_sends[1]
        assert rpc("read_my_match_messages", args, console)[0]["body"] == "Ready to play?"
        rpc("read_my_match_messages", args, other, status=403, code="42501")
        reply = {**args, "p_message_id": str(uuid4()), "p_body": "Your move!"}
        assert rpc("send_human_match_message", reply, console) == reply["p_message_id"]
        assert rpc("send_human_match_message", reply, console) == reply["p_message_id"]
        assert len(rpc("read_my_match_messages", args, player)) == 2
        assert sql(f"select count(*) from private.human_game_alert_events where match_id='{match}' "
                   f"and account_id='{second}' and event_type='message' and channel='email'") == "1"
        with TemporaryDirectory() as flash:
            def firmware(operation, **fields):
                result = subprocess.run([Path(os.environ["RUNNER_TEMP"]) / "amuslate-host-match"],
                    input=json.dumps({"account": second, "bearer": console, "match": match,
                                      "operation": operation, **fields}),
                    cwd=flash, text=True, capture_output=True, check=True, timeout=15, env=console_env)
                return json.loads(result.stdout)

            # Change each player's own preference and read the labels through both clients.
            rpc("set_my_display_preference", {"p_display_preference":"first_name"}, console)
            preference = page.get_by_label("Show at the table")
            lose_response.update(["set_my_display_preference", "get_my_account"])
            preference.select_option("first_name")
            page.get_by_role("button", name="Save profile").click()
            expect(page.get_by_role("button", name="Save profile")).to_be_hidden()
            page.get_by_role("button", name="Refresh player profile").click()
            expect(preference).to_have_value("first_name")

            page.get_by_role("button", name="Reconnect to match").click()
            expect(page.locator("#turn-info")).to_have_text("Robin Vale to play.")
            expect(page.get_by_label("Match messages")).to_contain_text("Robin Moss · Your move!")
            named = firmware("snapshot")["data"]
            expect(page.locator("#match-" + match)).to_contain_text("Robin Moss")
            assert firmware("list")["data"][0]["opponent_display_name"] == "Robin Vale"
            personal_list = rpc("list_authoritative_matches", {}, player)
            assert personal_list[0]["opponent_display_name"] == "Robin Moss"
            assert "first_name" not in personal_list[0] and "last_name" not in personal_list[0]
            assert rpc("list_authoritative_matches", {}, other) == []
            expect(page.get_by_label("Drop a disc")).to_have_accessible_description("Dark · Robin Vale (you) / Light · Robin Moss")
            assert [seat["display_name"] for seat in named["seats"]] == ["Robin Vale","Robin Moss"]
            assert rpc("find_player_by_username", {"p_username":"online_robin"}, console) == {
                "account_id": first, "username":"online_robin"}
            preference.select_option("username")
            page.get_by_role("button", name="Save profile").click()
            expect(page.get_by_role("status")).to_have_text("Profile saved.")
            rpc("set_my_display_preference", {"p_display_preference":"username"}, console)
            expire_request.add("apply_authoritative_command")
            page.get_by_role("button", name="Column 4, empty").click()
            expect(page.get_by_role("status")).to_contain_text("Could not confirm")
            assert renewed_accounts == [first]
            observed = firmware("snapshot")
            assert observed["accepted"]
            snapshot = observed["data"]
            assert snapshot["version"] == 4 and snapshot["public_state"]["board"][3] == 1
            for name, bearer in (("quit_authoritative_match", console), ("cancel_authoritative_match", player)):
                rpc(name, {**args, "p_action_id": str(uuid4()), "p_expected_version": 3}, bearer,
                    status=409, code="40001")
            stale = firmware("move", version=3, column=1)
            if stale["httpStatus"] != 409 or not stale["refresh"] or stale["cleared"]:
                print(f"::error::Stale move returned HTTP {stale['httpStatus']} "
                      f"with retry={stale['retry']}.")
                raise AssertionError("Console failed to classify the stale move")
            assert firmware("snapshot")["data"] == snapshot
            assert not firmware("discard", action=str(uuid4()))["cleared"]
            assert firmware("retry")["action"] == stale["action"]
            assert firmware("discard", action=stale["action"])["cleared"]
            interrupted = firmware("move", version=4, column=3, loseResponse=True)
            assert interrupted["retry"] and not interrupted["cleared"]
            # A new firmware process remounts its outbox and reuses exactly the staged action.
            replay = firmware("retry")
            assert replay["accepted"] and replay["cleared"] and replay["action"] == interrupted["action"]
            assert replay["data"]["version"] == 5
            page.reload()
            login()
            page.get_by_role("button", name="Connect Four · active", exact=False).click()
            expect(page.get_by_role("button", name="Column 4, dark, light")).to_be_enabled()
            composer = page.get_by_label("Message", exact=True)
            composer.fill("Still typing")
            lose_response.add("get_authoritative_match")
            retry = page.get_by_role("button", name="Reconnect to match")
            retry.focus()
            retry.press("Enter")
            expect(page.get_by_role("status")).to_contain_text("Could not confirm")
            expect(retry).to_be_focused()
            expect(page.get_by_label("Message", exact=True)).to_be_hidden()
            assert page.locator("#online-board button").count() == 0
            retry.click()
            expect(page.get_by_role("button", name="Column 4, dark, light")).to_be_enabled()
            lose_response.add("read_my_match_messages")
            retry.click()
            expect(page.get_by_role("status")).to_contain_text("Match messages are unavailable")
            expect(page.get_by_role("button", name="Column 4, dark, light")).to_be_enabled()
            expect(page.get_by_label("Message", exact=True)).to_be_hidden()
            retry.click()
            expect(page.get_by_label("Match messages")).to_contain_text("console_river · Your move!")
            expect(page.get_by_label("Message", exact=True)).to_be_visible()
            expect(composer).to_have_value("Still typing")
            assert len(commands) == 2 and commands[0] == commands[1]
            assert rpc("get_authoritative_match", args, console)["public_state"]["history"] == [3, 3]
            assert sql(f"select event_key from private.human_game_alert_events where match_id='{match}' "
                       f"and account_id='{first}' and event_type='your_turn' and channel='email'") == "5"
            lose_response.update(["set_my_human_game_alert", "get_my_human_game_alerts"])
            turn_email.uncheck()
            expect(page.get_by_role("status")).to_contain_text("Could not confirm the change")
            expect(turn_email).to_have_count(0)
            page.get_by_role("button", name="Refresh notification preferences").click()
            expect(turn_email).not_to_be_checked()
            expect(page.get_by_role("status")).to_have_text("Notification preferences reloaded from your account.")
            assert sql(f"select count(*) from private.human_game_alert_events where match_id='{match}' and account_id='{first}'") == "0"
            page.get_by_role("group", name="Game over").get_by_label("SMS").check()
            expect(page.get_by_role("status")).to_have_text("Game over preference saved.")
            for column in (0, 1):
                page.get_by_role("button", name=f"Column {column + 1}, empty").click()
                expect(page.get_by_role("button", name=f"Column {column + 1}, dark")).to_be_disabled()
                state = firmware("snapshot")["data"]
                ack = firmware("move", version=state["version"], column=6)
                assert ack["accepted"] and ack["cleared"]
                page.get_by_role("button", name="Reconnect to match").click()
                expect(page.get_by_role("button", name="Column 3, empty")).to_be_enabled()
            page.get_by_role("button", name="Column 3, empty").click()
            expect(page.locator("#turn-info")).to_have_text("online_robin wins.")
            assert page.locator("#online-board button:disabled").count() == 7
            terminal = firmware("snapshot")["data"]
            assert terminal["status"] == "completed" and terminal["active_seat"] is None
            assert terminal["public_state"]["history"] == [3,3,0,6,1,6,2]
            assert terminal["public_state"]["winner_seat"] == 0
            assert sql(f"select count(*) from private.human_game_alert_events where match_id='{match}' "
                       f"and account_id='{first}' and event_type='game_over' and channel='sms'") == "1"
            # Use opposite diagonals, a second-seat win and a draw to check both clients.
            fixtures = [
                ([0,1,1,2,4,2,2,3,4,3,5,3,3], "online_robin wins.", 0),
                ([6,5,5,4,2,4,4,3,2,3,1,3,3], "online_robin wins.", 0),
                ([6,0,6,1,5,2,5,3], "console_river wins.", 1),
                ([2,2,2,6,5,1,3,6,2,6,0,1,5,0,3,4,2,2,5,4,3,1,1,4,4,0,6,3,1,3,0,3,1,0,6,5,4,0,4,6,5,5],
                 "Draw.", None),
            ]
            for history, label, winner in fixtures:
                match = rpc("create_match", {"p_action_id": str(uuid4()), "p_game_id": "connect_four",
                            "p_game_mode": "online", "p_invited_users": [second]}, player)["match_id"]
                args = {"p_match_id": match}
                rpc("accept_match_invitation", args, console)
                rpc("start_authoritative_match", {**args, "p_action_id": str(uuid4()), "p_expected_version": 2}, player)
                page.get_by_role("button", name="Refresh matches").click()
                page.get_by_role("button", name="Connect Four · active", exact=False).click()
                expect(composer).to_have_value("")
                board = [0] * 42
                tested_full = False
                for index, column in enumerate(history):
                    if winner == 1 and index == 0:
                        # Wait until this browser has actually painted version three before advancing the server.
                        expect(page.get_by_role("button", name="Column 2, empty")).to_be_enabled()
                        rpc("apply_authoritative_command", {**args, "p_action_id": str(uuid4()),
                            "p_expected_version":3, "p_command":{"column":column}}, player)
                        page.locator("#online-board button").nth(1).click()
                        expect(page.get_by_role("status")).to_contain_text("The match changed")
                        page.get_by_role("button", name="Reconnect to match").click()
                    elif index % 2 == 0:
                        page.locator("#online-board button").nth(column).click()
                    else:
                        if winner is None and not tested_full:
                            full = next((c for c in range(7) if board[35+c]), None)
                            if full is not None:
                                denied = firmware("move", version=index+3, column=full)
                                assert denied["rejected"] and not denied["cleared"]
                                assert firmware("discard", action=denied["action"])["cleared"]
                                tested_full = True
                        result = firmware("move", version=index+3, column=column)
                        assert result["accepted"] and result["cleared"]
                        page.get_by_role("button", name="Reconnect to match").click()
                    turn_name = "console_river" if index % 2 == 0 else "online_robin"
                    expected = label if index == len(history)-1 else turn_name + " to play."
                    expect(page.locator("#turn-info")).to_have_text(expected)
                    entry = page.locator(f"#match-{match}")
                    if index == len(history)-1:
                        expect(entry).to_contain_text("completed")
                    else:
                        expect(entry).to_contain_text("Waiting for opponent" if index % 2 == 0 else "Your turn")
                    slot = next(i for i in range(column,42,7) if board[i] == 0)
                    board[slot] = 1 + index % 2
                    assert firmware("snapshot")["data"]["public_state"]["board"] == board
                    visible = page.locator("#online-board button").evaluate_all("""cols => cols.map(
                        col => Array.from(col.children, cell => cell.classList.contains('dark-disc') ? 1 :
                            cell.classList.contains('light-disc') ? 2 : 0).reverse())""")
                    assert visible == [board[c::7] for c in range(7)]
                if winner is None:
                    assert tested_full
                final = firmware("snapshot")["data"]
                assert final["status"] == "completed" and final["version"] == len(history)+3
                assert final["public_state"]["history"] == history and final["public_state"]["winner_seat"] == winner
                assert page.locator("#online-board button:disabled").count() == 7
            match = rpc("create_match", {"p_action_id": str(uuid4()), "p_game_id": "connect_four",
                        "p_game_mode": "online", "p_invited_users": [second]}, player)["match_id"]
            args = {"p_match_id": match}
            rpc("accept_match_invitation", args, console)
            rpc("start_authoritative_match", {**args, "p_action_id": str(uuid4()), "p_expected_version": 2}, player)
            page.get_by_role("button", name="Refresh matches").click()
            page.get_by_role("button", name="Connect Four · active", exact=False).click()
            page.get_by_role("button", name="Column 4, empty").click()
            expect(page.locator("#turn-info")).to_have_text("console_river to play.")
            composer.fill("See you next turn")
            page.get_by_role("button", name="Send", exact=True).click()
            expect(page.locator("#messages li").last).to_have_text("You · See you next turn")
            assert sql(f"select count(*) from private.human_game_alert_events where match_id='{match}' "
                       f"and account_id='{second}' and event_type='message'") == "1"
            lost_quit = firmware("quit", version=4, loseResponse=True)
            assert lost_quit["retry"]
            recovered = firmware("retry")
            assert recovered["cleared"] and recovered["action"] == lost_quit["action"]
            assert firmware("snapshot")["accessDenied"]
            assert sql(f"select count(*) from private.human_game_alert_events where match_id='{match}'") == "0"
            assert {"event":"message","channel":"email"} in rpc("get_my_human_game_alerts", {}, console)
            rpc("read_my_match_messages", args, console, status=403, code="42501")
            rpc("set_my_human_game_alert", {"p_event": "your_turn", "p_channel": "email", "p_enabled": True}, player)
            sql(f"select private.execute_authoritative_ai_turn('{match}',5)")
            assert sql(f"select count(*) from private.human_game_alert_events where match_id='{match}' "
                       "and event_type='your_turn'") == "0"
            composer.fill("Are you still there?")
            page.get_by_role("button", name="Send", exact=True).click()
            expect(page.get_by_role("status")).to_contain_text("closed to new messages")
            assert [row["body"] for row in rpc("read_my_match_messages", args, player)] == ["See you next turn"]
            expect(page.locator("#turn-info")).to_have_text("online_robin to play.")
            expect(page.get_by_label("Message", exact=True)).to_be_hidden()
            page.once("dialog", lambda dialog: dialog.accept())
            page.get_by_role("button", name="End for everyone").click()
            expect(page.get_by_role("status")).to_have_text("Match ended for everyone.")
            assert rpc("get_authoritative_match", args, player)["status"] == "cancelled"
            # Older matches remain reachable when this account has more than one page.
            for _ in range(8):
                invite = rpc("create_match", {"p_action_id": str(uuid4()), "p_game_id": "connect_four",
                             "p_game_mode": "online", "p_invited_users": [second]}, player)
                match_args = {"p_match_id": invite["match_id"]}
                rpc("accept_match_invitation", match_args, console)
                rpc("start_authoritative_match", {**match_args, "p_action_id": str(uuid4()),
                                                   "p_expected_version": 2}, player)
            expected = rpc("list_authoritative_matches", {"p_limit": 50}, player)
            assert 10 < len(expected) < 20
            first_page = firmware("list")
            assert first_page["accepted"] and len(first_page["data"]) == 10
            cursor = first_page["data"][-1]
            second_page = firmware("list", beforeCreatedAt=cursor["created_at"], beforeMatchId=cursor["match_id"])
            assert second_page["accepted"] and 0 < len(second_page["data"]) < 10
            console_rows = first_page["data"] + second_page["data"]
            assert console_rows == rpc("list_authoritative_matches", {"p_limit": 50}, console)
            # After leaving, the console loses that seat. The browser owner still has its history.
            assert [row["match_id"] for row in console_rows] == [
                row["match_id"] for row in expected if row["match_id"] != match]
            assert all(row["your_seat"] == 1 for row in console_rows)
            page.get_by_role("button", name="Refresh matches").click()
            entries = page.locator("#match-list button")
            expect(entries).to_have_count(10)
            older = page.get_by_role("button", name="Load older matches")
            older.click()
            expect(entries).to_have_count(len(expected))
            assert entries.all_text_contents() == [
                f"Connect Four · {row['status']} · {row['match_id'][:8]} · {row['opponent_display_name']}" +
                ((" · Your turn" if row["active_seat"] == row["your_seat"] else " · Waiting for opponent")
                 if row["status"] == "active" else "") for row in expected]
            expect(older).to_be_hidden()
            entries.last.click()
            expect(page.locator("#turn-info")).to_have_text("online_robin wins.")
            # Two signed-in tabs share a move outbox. The second tab may reconnect
            # the first tab's interrupted move, but cannot substitute a different column.
            match = expected[1]["match_id"]
            page.locator("#match-" + match).click()
            peer = context.new_page()
            peer.route("https://fixture.invalid/**", service)
            peer.goto(page.url)
            login(peer)
            peer.locator("#match-" + match).click()
            lose_request.add("apply_authoritative_command")
            page.get_by_role("button", name="Column 1, empty").click()
            expect(page.get_by_role("status")).to_contain_text("Could not confirm")
            peer.get_by_role("button", name="Column 2, empty").click()
            expect(peer.get_by_role("status")).to_contain_text("Another match action is pending")
            assert firmware("snapshot")["data"]["public_state"]["history"] == []
            peer_retry = peer.get_by_role("button", name="Reconnect to match")
            peer_retry.click()
            expect(peer.get_by_role("button", name="Column 1, dark")).to_be_disabled()
            assert commands[-1] == withheld_moves[-1]
            assert firmware("snapshot")["data"]["public_state"]["history"] == [0]
            assert firmware("move", version=4, column=6)["accepted"]
            for tab in (page, peer):
                tab.get_by_role("button", name="Reconnect to match").click()
                expect(tab.get_by_role("button", name="Column 7, light")).to_be_enabled()
            page.get_by_role("button", name="Column 3, empty").click()
            expect(page.get_by_role("button", name="Column 3, dark")).to_be_disabled()
            peer.get_by_role("button", name="Column 4, empty").click()
            expect(peer.get_by_role("status")).to_contain_text("The match changed")
            peer_retry.click()
            expect(peer.get_by_role("button", name="Column 3, dark")).to_be_disabled()
            expect(peer.get_by_role("button", name="Column 4, empty")).to_be_disabled()
            assert firmware("snapshot")["data"]["public_state"]["history"] == [0,6,2]
            # Revoking only this tab's refresh grant leaves the other tab's match intact.
            code, _ = auth_request("logout?scope=local", {}, tab_grants.pop(peer))
            assert code in (200,204)
            expire_request.add("get_authoritative_match")
            peer_retry.click()
            expect(peer.get_by_role("status")).to_have_text("Sign in to continue.")
            expect(peer.locator("#member")).to_be_hidden()
            expect(peer.locator("#online-board button")).to_have_count(0)
            expect(peer.locator("#messages li")).to_have_count(0)
            expect(peer.get_by_label("Password")).to_have_value("")
            page.get_by_role("button", name="Reconnect to match").click()
            expect(page.get_by_role("button", name="Column 3, dark")).to_be_visible()
            assert firmware("snapshot")["data"]["public_state"]["history"] == [0,6,2]
            peer.close()
            # A second signed-in client leaves while this browser has an unconfirmed move.
            match = expected[0]["match_id"]
            entries.first.click()
            lose_response.add("send_human_match_message")
            composer.fill("A message before the busy conversation")
            page.get_by_role("button", name="Send", exact=True).click()
            expect(page.get_by_role("status")).to_contain_text("Could not confirm")
            lookup = {"p_match_id": match, "p_message_id": message_sends[-1]["p_message_id"]}
            assert rpc("has_my_match_message", lookup, player) is True
            for bearer in (console, other):
                assert rpc("has_my_match_message", lookup, bearer) is False
            for index in range(54):
                rpc("send_human_match_message", {"p_match_id": match, "p_message_id": f"fedcba98-0000-4000-8000-{index:012x}",
                    "p_body": f"Later reply {index}"}, console)
            sql(f"update public.match_messages set created_at=now() where match_id='{match}' and sender_id='{second}'")
            cursor_args = {"p_match_id":match, "p_before_id":lookup["p_message_id"]}
            rpc("read_my_match_messages", cursor_args, player, status=400, code="22023")
            rpc("read_my_match_messages", cursor_args, other, status=403, code="42501")
            page.get_by_role("button", name="Reconnect to match").click()
            expect(page.get_by_role("status")).to_have_text("Your last message was delivered.")
            expect(page.locator("#messages li")).to_have_count(50)
            older_chat = page.get_by_role("button", name="Load older messages")
            lose_response.add("read_my_match_messages")
            older_chat.click()
            expect(page.get_by_role("status")).to_contain_text("Could not confirm")
            expect(page.locator("#messages li")).to_have_count(50)
            older_chat.press("Enter")
            expect(page.locator("#messages li")).to_have_count(55)
            expect(page.locator("#messages li").first).to_be_focused()
            expect(older_chat).to_be_hidden()
            assert page.locator("#messages li").all_text_contents() == ["You · A message before the busy conversation"] + [
                f"console_river · Later reply {i}" for i in range(54)]
            expect(composer).to_have_value("")
            lose_request.add("apply_authoritative_command")
            page.get_by_role("button", name="Column 1, empty").click()
            expect(page.get_by_role("status")).to_contain_text("Could not confirm")
            departed = rpc("quit_authoritative_match", {"p_match_id": match,
                           "p_action_id": str(uuid4()), "p_expected_version": 3}, player)
            assert departed["action"] == "replaced_with_intermediate_ai"
            assert rpc("has_my_match_message", lookup, player) is False
            page.get_by_role("button", name="Reconnect to match").click()
            expect(page.get_by_role("status")).to_contain_text("Access to this action was denied")
            expect(page.locator("#arena")).to_be_hidden()
            expect(page.get_by_role("button", name="Reconnect previous match")).to_be_hidden()
            assert firmware("snapshot")["data"]["public_state"]["history"] == []
            # Another device relinquishes the browser's seat while its composer is still open.
            match = expected[2]["match_id"]
            page.locator("#match-" + match).click()
            composer.fill("Message from my former seat")
            rpc("quit_authoritative_match", {"p_match_id":match,"p_action_id":str(uuid4()),"p_expected_version":3}, player)
            page.get_by_role("button", name="Send", exact=True).click()
            expect(page.get_by_role("status")).to_contain_text("Access to this action was denied")
            expect(page.locator("#arena")).to_be_hidden()
            expect(page.locator("#messages li")).to_have_count(0)
            expect(page.get_by_role("button", name="Reconnect previous match")).to_be_hidden()
            assert rpc("read_my_match_messages", {"p_match_id":match}, console) == []
            # Stale controls for a departed seat must clear the private view
            # immediately, even when the first definitive refusal is a command.
            for index, label in [(3, "Column 2, empty"), (4, "Leave match"), (5, "End for everyone")]:
                match = expected[index]["match_id"]
                page.locator("#match-" + match).click()
                expect(composer).to_be_visible()
                rpc("quit_authoritative_match", {"p_match_id":match, "p_action_id":str(uuid4()),
                    "p_expected_version":3}, player)
                if index != 3:
                    page.once("dialog", lambda dialog: dialog.accept())
                page.get_by_role("button", name=label, exact=True).click()
                expect(page.get_by_role("status")).to_contain_text("Access to this action was denied")
                expect(page.locator("#arena")).to_be_hidden()
                expect(page.get_by_role("button", name="Reconnect previous match")).to_be_hidden()
                assert firmware("snapshot")["data"]["public_state"]["history"] == []
            # Reverse the seats. Only the host can start or end this match.
            match = rpc("create_match", {"p_action_id":str(uuid4()), "p_game_id":"connect_four",
                        "p_game_mode":"online", "p_invited_users":[first]}, console)["match_id"]
            page.get_by_role("button", name="Refresh matches").click()
            accept = page.get_by_role("button", name="Accept invitation")
            lose_request.add("accept_match_invitation")
            accept.click()
            expect(page.get_by_role("status")).to_contain_text("Review your updated matches.")
            expect(accept).to_be_enabled()
            lose_response.add("accept_match_invitation")
            accept.click()
            expect(page.locator("#lobbies")).to_contain_text("Waiting for the other player")
            staged = firmware("start", version=2, loseResponse=True)
            assert staged["retry"]
            begun = firmware("retry")
            assert begun["accepted"] and begun["action"] == staged["action"] and begun["data"]["version"] == 3
            page.get_by_role("button", name="Refresh matches").click()
            page.locator("#match-" + match).click()
            board = page.get_by_label("Drop a disc")
            expect(board).to_have_accessible_description("Dark · console_river / Light · online_robin (you)")
            expect(board.get_by_role("button", name="Column 1, empty")).to_be_disabled()
            expect(page.get_by_role("button", name="End for everyone")).to_be_hidden()
            rpc("cancel_authoritative_match", {"p_match_id":match, "p_action_id":str(uuid4()),
                "p_expected_version":3}, player, status=403, code="42501")
            page.get_by_role("button", name="Close Connect Four to new matches").click()
            expect(page.get_by_role("status")).to_have_text("Connect Four is closed to new matches.")
            rpc("create_match", {"p_action_id":str(uuid4()), "p_game_id":"connect_four",
                "p_game_mode":"online", "p_invited_users":[first]}, console, status=400, code="22023")
            composer.fill("Draft while waiting")
            # Opt in while waiting. A failed first read leaves the board intact.
            page.clock.install()
            lose_response.add("get_authoritative_match")
            watch = page.get_by_label("Check for opponent moves while I wait")
            watch.check()
            expect(page.get_by_role("status")).to_contain_text("Checking again")
            expect(board.get_by_role("button", name="Column 3, empty")).to_be_disabled()
            assert firmware("move", version=3, column=2)["accepted"]
            composer.focus()
            page.clock.fast_forward(15000)
            expect(board.get_by_role("button", name="Column 3, dark")).to_be_enabled()
            expect(composer).to_be_focused()
            expect(composer).to_have_value("Draft while waiting")
            watch.uncheck()
            board.get_by_role("button", name="Column 3, dark").click()
            expect(board.get_by_role("button", name="Column 3, dark, light")).to_be_disabled()
            view = firmware("snapshot")["data"]
            assert view["your_seat"] == 0 and view["public_state"]["history"] == [2,2]
            # A stored code-only reply from the console schema is readable in Chromium.
            sql(f"insert into public.match_messages(match_id,sender_id,quick_reply_code) "
                f"values('{match}','{second}','thoughts')")
            page.get_by_role("button", name="Reconnect to match").click()
            expect(page.locator("#messages")).to_contain_text("console_river · Thoughts?")
            for phrase, code in [("Good move!", "good_move"), ("Nice play!", None)]:
                page.get_by_role("button", name=phrase, exact=True).click()
                expect(composer).to_be_focused()
                expect(composer).to_have_value(phrase)
                page.get_by_role("button", name="Send", exact=True).click()
                expect(page.locator("#messages li").last).to_have_text("You · " + phrase)
                sent = rpc("read_my_match_messages", {"p_match_id":match}, console)[-1]
                assert sent["body"] == phrase and sent["quick_reply_code"] == code and not sent["mine"]
            # Exchange full-size messages through the compiled console HTTPS transport.
            # The browser still uses its usual 50-row page; the console requests four.
            prior = firmware("messages")
            assert prior["accepted"] and [row["body"] for row in prior["data"]] == ["Thoughts?", "Good move!", "Nice play!"]
            assert [row["mine"] for row in prior["data"]] == [True,False,False]
            texts = []
            for index in range(5):
                body = str(index) + "🎲" * 239
                ident = str(uuid4())
                texts.append(body)
                if index == 0:
                    assert firmware("sendMessage", id=ident, body=body, loseResponse=True)["retry"]
                sent = firmware("sendMessage", id=ident, body=body)
                assert sent["accepted"] and sent["data"] == ident
            latest = firmware("messages")
            assert latest["accepted"] and [row["body"] for row in latest["data"]] == texts[1:]
            cursor = latest["data"][0]
            prior = firmware("messages", beforeCreatedAt=cursor["created_at"], beforeId=cursor["id"])
            assert prior["accepted"] and [row["body"] for row in prior["data"]] == ["Thoughts?", "Good move!", "Nice play!", texts[0]]
            rpc("read_my_match_messages", {"p_match_id":match,"p_limit":51}, console, status=400, code="22023")
            page.get_by_role("button", name="Reconnect to match").click()
            expect(page.locator("#messages li")).to_have_count(8)
            assert page.locator("#messages li").all_text_contents()[-5:] == ["console_river · " + body for body in texts]
            composer.fill("x" * 241)
            previous_sends = len(message_sends)
            page.get_by_role("button", name="Send", exact=True).click()
            expect(page.get_by_role("status")).to_have_text("Use 240 characters or fewer.")
            assert len(message_sends) == previous_sends
            full_message = "🎲" * 240
            composer.fill(full_message)
            expect(composer).to_have_value(full_message)
            page.get_by_role("button", name="Send", exact=True).click()
            expect(page.locator("#messages li").last).to_have_text("You · " + full_message)
            assert firmware("messages")["data"][-1]["body"] == full_message
            # A legitimate unbroken message must wrap inside a phone-width match room.
            unbroken = "a" * 240
            composer.fill(unbroken)
            page.get_by_role("button", name="Send", exact=True).click()
            expect(page.locator("#messages li").last).to_have_text("You · " + unbroken)
            for width in (320,390):
                page.set_viewport_size({"width":width,"height":700})
                assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
                assert page.locator("#messages li").last.evaluate("row=>row.scrollWidth <= row.clientWidth")
            staged = firmware("cancel", version=5, loseResponse=True)
            assert staged["retry"]
            ended = firmware("retry")
            assert ended["accepted"] and ended["action"] == staged["action"] and ended["data"]["version"] == 6
            page.get_by_role("button", name="Reconnect to match").click()
            expect(page.locator("#turn-info")).to_have_text("Match cancelled.")
            assert board.locator("button:disabled").count() == 7
        rpc("revoke_device_pairing", {"p_device_id": device}, console, status=403, code="42501")
        page.once("dialog", lambda dialog: dialog.dismiss())
        kitchen.get_by_role("button", name="Unpair console").click()
        expect(kitchen).to_be_visible()
        lose_request.add("revoke_device_pairing")
        page.once("dialog", lambda dialog: dialog.accept())
        kitchen.get_by_role("button", name="Unpair console").click()
        expect(page.get_by_role("status")).to_contain_text("This console is still paired.")
        assert device_command("heartbeat")["accepted"]
        lose_response.add("revoke_device_pairing")
        page.once("dialog", lambda dialog: dialog.accept())
        kitchen.get_by_role("button", name="Unpair console").click()
        expect(page.get_by_role("status")).to_have_text("Console unpaired.")
        expect(kitchen).to_have_count(0)
        revoked = device_command("heartbeat")
        assert revoked["denied"] and not revoked["scanAuthorized"]
        assert rpc("get_my_recovery_controls", {}, player) == []
        assert sql(f"select count(*) from public.devices where id='{device}' and "
                   "owner_id is null and credential_hash is null and not location_tracking_enabled") == "1"
        page.get_by_role("button", name="Open Connect Four to new matches").click()
        expect(page.get_by_role("button", name="Close Connect Four to new matches")).to_be_visible()
        oldest = []
        for _ in range(51):
            invited_match = rpc("create_match", {"p_action_id":str(uuid4()), "p_game_id":"connect_four",
                "p_game_mode":"online", "p_invited_users":[first]}, console)
            oldest.append(invited_match["match_id"])
        sql("update public.matches set created_at=now() where status='pending'")
        ordered = sorted(oldest, reverse=True)
        assert [row["match_id"] for row in rpc("list_my_connect_four_lobbies", {}, player)] == ordered[:50]
        assert rpc("list_my_connect_four_lobbies", {}, other) == []
        rpc("list_my_connect_four_lobbies", {"p_before_match_id":ordered[0]}, player, status=400, code="22023")
        page.get_by_role("button", name="Refresh matches").click()
        pending_items = page.locator("#lobbies li")
        expect(pending_items).to_have_count(10)
        older_invitations = page.get_by_role("button", name="Load older invitations")
        lose_response.add("list_my_connect_four_lobbies")
        older_invitations.click()
        expect(page.get_by_role("status")).to_have_text("Could not load pending invitations.")
        expect(pending_items).to_have_count(10)
        for size in (20,30,40,50,51):
            older_invitations.click()
            expect(pending_items).to_have_count(size)
        expect(older_invitations).to_be_hidden()
        assert [label.split(" · ")[1][:8] for label in pending_items.all_text_contents()] == [mid[:8] for mid in ordered]
        pending_items.last.get_by_role("button", name="Accept invitation").click()
        expect(pending_items).to_have_count(10)
        assert rpc("list_my_connect_four_lobbies", {"p_limit":1, "p_before_created_at":
                   sql(f"select created_at from public.matches where id='{ordered[-2]}'"),
                   "p_before_match_id":ordered[-2]}, console)[0]["can_start"]
        interrupt_logout.add(page)
        page.get_by_role("button", name="Sign out").click()
        expect(page.get_by_role("status")).to_have_text("Signed out of this page. The account service could not confirm sign-out.")
        expect(page.get_by_label("Password")).to_be_visible()
        expect(page.get_by_label("Drop a disc")).to_be_hidden()
        assert not errors, errors
        browser.close()
        server.shutdown()


if __name__ == "__main__":
    try:
        main()
    except Exception as error:
        if os.environ.get("GITHUB_ACTIONS"):
            frames = traceback.extract_tb(error.__traceback__)
            frame = next(frame for frame in reversed(frames) if frame.filename == __file__)
            print(f"::error file=web-portal/test/integration/shared_match.py,line={frame.lineno}::"
                  f"{type(error).__name__} in {frame.name}")
        raise
