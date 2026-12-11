"""One Chromium player and one firmware-format HTTP player share a disposable SQL match."""
import json
import os
import shutil
import sys
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread
from uuid import uuid4

from playwright.sync_api import expect, sync_playwright

sys.path.insert(0, str(Path("reference/supabase/tests").resolve()))
from authoritative_api_http import (ACCOUNT_FUNCTIONS, CLIENT_FUNCTIONS, request, rpc,
                                    sql, token, wait_for_postgrest)


def main():
    assert os.environ["AMUSLATE_TEST_POSTGREST_URL"] == "http://127.0.0.1:3106"
    wait_for_postgrest()
    first, second, outsider = (str(uuid4()) for _ in range(3))
    player, console, other = map(token, (first, second, outsider))
    sql(f"insert into auth.users values ('{first}'),('{second}'),('{outsider}'); "
        f"insert into public.profiles(id,display_name) values ('{first}','One'),('{second}','Two'); "
        "insert into public.games(id,title,category,min_players,max_players,supported_modes) "
        "values('connect_four','Connect Four','grid_strategy',2,2,array['online']) on conflict do nothing; "
        f"grant execute on function {CLIENT_FUNCTIONS},{ACCOUNT_FUNCTIONS} to authenticated")
    match = rpc("create_match", {"p_action_id": str(uuid4()), "p_game_id": "connect_four",
                "p_game_mode": "online", "p_invited_users": [second]}, player)["match_id"]
    args = {"p_match_id": match}
    rpc("accept_match_invitation", args, console)
    rpc("start_authoritative_match", {**args, "p_action_id": str(uuid4()), "p_expected_version": 2}, player)
    rpc("get_authoritative_match", args, other, status=403, code="42501")
    rpc("get_authoritative_match", args, status=401, code="42501")

    handler = partial(SimpleHTTPRequestHandler, directory="web-portal/dist")
    with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server, sync_playwright() as pw:
        Thread(target=server.serve_forever, daemon=True).start()
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 390, "height": 844})
        errors = []
        commands = []
        page.on("pageerror", lambda error: errors.append(str(error)))

        def service(route):
            req = route.request
            path = req.url.removeprefix("https://fixture.invalid")
            # The account provider is a fixture. Every match and profile RPC uses real PostgreSQL authorization.
            if path == "/auth/v1/token?grant_type=password":
                assert req.post_data_json == {"email": "one@example.test", "password": "fixture-password"}
                route.fulfill(json={"user": {"id": first}, "access_token": player})
                return
            if path == "/auth/v1/logout?scope=local":
                route.fulfill(status=204)
                return
            assert path.startswith("/rest/v1/rpc/")
            bearer = req.headers["authorization"].removeprefix("Bearer ")
            code, body = request(path.removeprefix("/rest/v1"), req.post_data_json, bearer)
            if path.endswith("/apply_authoritative_command"):
                commands.append(req.post_data_json)
                if len(commands) == 1 and code == 200:
                    route.abort("failed")  # Server committed. Browser missed its acknowledgement.
                    return
            route.fulfill(status=code, content_type="application/json", body=json.dumps(body))

        page.route("https://fixture.invalid/**", service)
        page.goto(f"http://127.0.0.1:{server.server_port}/matches.html")

        def login():
            page.get_by_label("Email", exact=True).fill("one@example.test")
            page.get_by_label("Password").fill("fixture-password")
            page.get_by_role("button", name="Sign in", exact=True).click()
            expect(page.get_by_role("button", name="Connect Four · active", exact=False)).to_be_visible()

        login()
        page.get_by_label("First name", exact=True).fill("Robin")
        page.get_by_label("Last name").fill("Vale")
        page.get_by_label("Username", exact=True).fill("online_robin")
        page.get_by_role("button", name="Save profile").click()
        expect(page.get_by_role("status")).to_have_text("Profile saved.")
        assert rpc("get_my_account", {}, player)["username"] == "online_robin"
        page.get_by_role("button", name="Connect Four · active", exact=False).click()
        page.get_by_role("button", name="Column 4, empty").click()
        expect(page.get_by_role("status")).to_contain_text("Could not confirm")
        snapshot = rpc("get_authoritative_match", args, console)
        assert snapshot["version"] == 4 and snapshot["public_state"]["board"][3] == 1
        # Identical RPC envelope to AuthoritativeMatchClient::retry on the ESP32.
        move = {**args, "p_action_id": str(uuid4()), "p_expected_version": 4, "p_command": {"column": 3}}
        assert rpc("apply_authoritative_command", move, console)["version"] == 5
        page.reload()
        login()
        page.get_by_role("button", name="Connect Four · active", exact=False).click()
        expect(page.get_by_role("button", name="Column 4, dark, light")).to_be_enabled()
        assert len(commands) == 2 and commands[0] == commands[1]
        assert rpc("get_authoritative_match", args, console)["public_state"]["history"] == [3, 3]
        page.get_by_role("button", name="Sign out").click()
        expect(page.get_by_label("Password")).to_be_visible()
        expect(page.get_by_label("Drop a disc")).to_be_hidden()
        assert not errors, errors
        browser.close()
        server.shutdown()


if __name__ == "__main__":
    main()
