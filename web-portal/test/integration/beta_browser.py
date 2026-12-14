"""Redeem true GoTrue invitations and send private feedback through Chromium."""
from functools import partial
from http.client import HTTPConnection
from http.server import BaseHTTPRequestHandler, SimpleHTTPRequestHandler, ThreadingHTTPServer
import json
import os
from pathlib import Path
import shutil
import ssl
import subprocess
from tempfile import TemporaryDirectory
from threading import Thread
from uuid import uuid4

from playwright.sync_api import expect, sync_playwright

from console_tls import certificate
from shared_match import request, rpc, sql, token


def call_auth(method, path, body=None, headers=None):
    connection = HTTPConnection("127.0.0.1", 9999, timeout=10)
    try:
        connection.request(method, path, body, headers or {})
        response = connection.getresponse()
        return response.status, response.read()
    finally:
        connection.close()


class AuthProxy(BaseHTTPRequestHandler):
    def log_message(self, *_args):
        pass

    def forward(self):
        body = self.rfile.read(int(self.headers.get("Content-Length", "0")))
        status, content = call_auth(self.command, self.path.removeprefix("/auth/v1"),
                                    body, dict(self.headers))
        self.send_response(status)
        self.send_header("Content-Type", "application/json")
        self.send_header("Content-Length", str(len(content)))
        self.end_headers()
        self.wfile.write(content)

    do_GET = do_POST = forward


def main():
    code, response = call_auth("POST", "/signup", json.dumps({
        "email": "uninvited@example.test", "password": "fixture-password",
    }), {"Content-Type": "application/json"})
    assert code == 422 and json.loads(response)["error_code"] == "signup_disabled", (code, response)

    sql("insert into private.beta_roster(number,address) values "
        "(0,'one@example.test'),(1,'beta-tester@example.test')")
    sql("update private.preview_site_owner set account_id="
        "(select id from auth.users where email='one@example.test')")
    with (TemporaryDirectory() as tmp, ThreadingHTTPServer(("127.0.0.1", 0), AuthProxy) as auth_proxy,
          ThreadingHTTPServer(("127.0.0.1", 0), partial(SimpleHTTPRequestHandler,
                              directory="web-portal/dist")) as portal, sync_playwright() as pw):
        cert, key = certificate(Path(tmp), "Amuslate beta fixture")
        tls = ssl.SSLContext(ssl.PROTOCOL_TLS_SERVER)
        tls.load_cert_chain(cert, key)
        auth_proxy.socket = tls.wrap_socket(auth_proxy.socket, server_side=True)
        Thread(target=auth_proxy.serve_forever, daemon=True).start()
        Thread(target=portal.serve_forever, daemon=True).start()

        generated = subprocess.run(
            ["node", "web-portal/scripts/beta-invite.mjs", "beta-tester@example.test"],
            env={**os.environ, "NODE_EXTRA_CA_CERTS": str(cert),
                 # This proxy serves GoTrue only. Retain native single-use invite coverage.
                 # The 48-hour tester path uses PostgREST and the beta-access function.
                 "AMUSLATE_BETA_LINK_MODE": "owner",
                 "AMUSLATE_BETA_SITE_ORIGIN": "https://beta.fixture.invalid",
                 "AMUSLATE_BETA_AUTH_ORIGIN": f"https://127.0.0.1:{auth_proxy.server_port}",
                 "AMUSLATE_BETA_PUBLISHABLE_KEY": "sb_publishable_test",
                 "AMUSLATE_BETA_ADMIN_KEY": token(uuid4(), "service_role")},
            capture_output=True, text=True, timeout=20,
        )
        assert generated.returncode == 0, generated.stderr
        invite = generated.stdout.strip().removeprefix("https://beta.fixture.invalid")
        assert invite.startswith("/beta-invite.html#invite=")
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        context = browser.new_context(viewport={"width": 320, "height": 700})
        lost_feedback_reply = True
        email, password = "beta-tester@example.test", "beta-test-password"
        submit_ids, grants = [], {}

        def service(route):
            nonlocal lost_feedback_reply
            req = route.request
            path = req.url.removeprefix("https://fixture.invalid")
            headers = req.headers
            if path.startswith("/auth/v1/"):
                code, body = call_auth(req.method, path.removeprefix("/auth/v1"), req.post_data, headers)
                if code == 200 and path == "/auth/v1/token?grant_type=password":
                    grants[req.post_data_json["email"]] = json.loads(body)["access_token"]
            else:
                bearer = headers["authorization"].removeprefix("Bearer ")
                code, value = request(path.removeprefix("/rest/v1"), req.post_data_json, bearer)
                if path.endswith("/submit_beta_feedback"):
                    submit_ids.append(req.post_data_json["p_request_id"])
                    if lost_feedback_reply and code == 200:
                        lost_feedback_reply = False
                        route.abort("failed")
                        return
                body = json.dumps(value)
            route.fulfill(status=code, body=body, content_type="application/json")

        context.route("https://fixture.invalid/**", service)
        url = f"http://127.0.0.1:{portal.server_port}"
        tester = context.new_page()
        tester.goto(url + invite)
        setup = tester.get_by_label("New password")
        expect(setup).to_be_visible()
        assert "#" not in tester.url
        setup.fill(password)
        tester.get_by_role("button", name="Accept invitation").click()
        expect(tester.get_by_role("status")).to_contain_text("Your beta account is ready.")
        reused = context.new_page()
        reused.goto(url + invite)
        reused.get_by_label("New password").fill(password)
        reused.get_by_role("button", name="Accept invitation").click()
        expect(reused.get_by_role("status")).to_contain_text("expired or was used")
        reused.close()

        owner_page = context.new_page()

        def login(page, address, secret):
            page.goto(url + "/matches.html" + ("#beta-admin" if page == owner_page else ""))
            expect(page.get_by_role("status")).to_have_text("Sign in with your invited beta account.")
            expect(page.get_by_role("button", name="Create account")).to_have_count(0)
            page.get_by_label("Email", exact=True).fill(address)
            page.get_by_label("Password", exact=True).fill(secret)
            page.get_by_role("button", name="Sign in", exact=True).click()
            expect(page.get_by_role("button", name="Sign out")).to_be_visible()

        login(tester, email, password)
        expect(tester.locator("#beta-identity")).to_have_text("Beta User 1")
        expect(tester.locator(".admin-nav")).to_be_hidden()
        tester.locator('dialog input[value="4"]').check()
        tester.locator("dialog textarea").fill("Account setup was simple.")
        tester.locator("dialog[open] .primary").click()
        expect(tester.locator("dialog[open]")).to_have_count(0)
        rpc("manage_beta_feedback", {}, grants[email], status=403, code="42501")
        tester.locator("#beta-feedback summary").click()
        tester.get_by_role("combobox", name="Category", exact=True).select_option("Gameplay")
        tester.get_by_label("Game (optional)").fill("Connect Four")
        tester.get_by_role("textbox", name="Comments", exact=True).fill("The game opened on my phone.")
        send = tester.get_by_role("button", name="Send feedback")
        send.click()
        expect(tester.locator("#beta-feedback-status")).to_have_text("Feedback was not confirmed. Try sending it again.")
        send.click()
        expect(tester.locator("#beta-feedback-status")).to_have_text("Feedback sent. Thank you!")
        assert len(submit_ids) == 2 and submit_ids[0] == submit_ids[1]
        expect(tester.locator("#beta-inbox")).to_be_hidden()
        rpc("list_beta_feedback", {}, grants[email], status=403, code="42501")
        assert request("/rpc/list_beta_feedback", {})[0] == 401

        tester.get_by_role("combobox", name="Category", exact=True).select_option("Website design")
        tester.get_by_role("textbox", name="Comments", exact=True).fill("Follow-up is fine.")
        tester.get_by_label("The owner may contact me", exact=False).check()
        send.click()
        expect(tester.get_by_role("status").filter(has_text="Feedback sent. Thank you!")).to_be_visible()
        tester.get_by_role("button", name="Sign out").click()
        expect(tester.locator("#beta-feedback-form")).to_be_hidden()
        expect(tester.locator("#beta-feedback-status")).to_be_empty()

        owner = owner_page
        login(owner, "one@example.test", "fixture-password")
        expect(owner.locator("#beta-identity")).to_have_text("Amuslate Admin")
        # The legacy inbox still redacts contact details unless opted in.
        code, reports = request("/rpc/list_beta_feedback", {}, grants["one@example.test"])
        assert code == 200 and len(reports) == 2
        assert reports[0]["contact"] == email and reports[1]["contact"] is None
        owner.get_by_role("button", name="Inbox", exact=True).click()
        inbox = owner.locator("#beta-admin")
        expect(inbox).to_be_visible()
        expect(inbox.locator("article")).to_have_count(3)
        expect(inbox).to_contain_text("Account setup was simple.")
        expect(inbox).to_contain_text("The game opened")
        expect(inbox).to_contain_text("Follow-up is fine.")
        expect(inbox.locator("article").filter(has_text="Follow-up requested")).to_have_count(1)
        assert owner.evaluate("document.documentElement.scrollWidth") == 320
        browser.close()
        auth_proxy.shutdown()
        portal.shutdown()
    print("Beta invitation, closed signup, feedback retry and owner-only inbox passed.")


if __name__ == "__main__":
    main()
