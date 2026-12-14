"""Exercise real table commands and SQL with two isolated browser identities.
Only account services and the Edge transport are fixtures.
"""
import base64
import json
import os
import subprocess
import threading
import uuid
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from playwright.sync_api import sync_playwright, expect

root = Path(__file__).resolve().parents[3]
server = ThreadingHTTPServer(("127.0.0.1", 0), partial(SimpleHTTPRequestHandler, directory=str(root / "web-portal/dist")))
threading.Thread(target=server.serve_forever, daemon=True).start()
url = f"http://127.0.0.1:{server.server_port}/matches.html#online"
service = subprocess.Popen(["node", "browser-fixture.mjs"], cwd=root / "supabase/functions/table",
                           text=True, stdin=subprocess.PIPE, stdout=subprocess.PIPE)
fixture = json.loads(service.stdout.readline())
errors = []
snapshots = {}

def table(actor, body):
    print(json.dumps(dict(actor=actor,body=body)),file=service.stdin,flush=True)
    reply = json.loads(service.stdout.readline())
    assert reply is not None, body
    return reply


def account(browser, i, width):
    context = browser.new_context(viewport={"width":width, "height":840}, has_touch=i == 1, is_mobile=i == 1)
    context.add_init_script("""window.turnAlerts = []
        window.Notification = class {
            static permission = 'granted'
            constructor(title, options) { window.turnAlerts.push(options.body) }
        }
    """)
    page = context.new_page()
    page.set_default_timeout(15000)
    page.on("pageerror", lambda error: errors.append(str(error)))
    uid = fixture["ids"][i]
    token = "x." + base64.urlsafe_b64encode(json.dumps({"sub":uid}).encode()).decode().rstrip("=") + ".x"
    def route(request):
        req = request.request
        name = req.url.split("?")[0].split("/")[-1]
        data = {
            "token":dict(access_token=token,refresh_token="fixture",user=dict(id=uid,email=f"{i}@account.invalid")),
            "activate_beta_identity":f"Beta User {i+1}", "get_my_account":dict(account_id=uid),
            "beta_lobby_overview":dict(players=[f"Beta User {2-i}"],games=["connect_four"],updates=[]),
            "list_my_connect_four_lobbies":[], "list_authoritative_matches":[], "beta_round1":{},
            "get_my_catalog_controls":None, "next_beta_question":None, "get_my_recovery_controls":[],
            "user":dict(id=uid)
        }
        if name == "table":
            assert req.headers["authorization"] == "Bearer "+token
            data[name] = table(uid,req.post_data_json)
            if req.post_data_json["action"] == "read":
                snapshots[i] = data[name]
        if name not in data:
            errors.append(name)
        request.fulfill(body=json.dumps(data.get(name)),content_type="application/json",headers={"Access-Control-Allow-Origin":"*"})
    page.route("https://accounts.invalid/**",route)
    page.goto(url)
    page.locator("#credentials [name=email]").fill(f"{i}@account.invalid")
    page.locator("#credentials [name=password]").fill("testing-only")
    page.locator("#credentials [value=login]").click()
    expect(page.locator("#game-field option")).to_have_count(24,timeout=20000)
    page.evaluate("""async views=>{
        const {drawTable}=await import('./assets/tables.mjs')
        const wrapper=document.createElement('section')
        document.getElementById('online-games').append(wrapper)
        for (const view of views){
            drawTable(wrapper,view,view.game_slug,()=>{})
            const r=wrapper.firstChild.getBoundingClientRect()
            if(!r.width||Math.abs(r.width/r.height-5/3)>.01||document.documentElement.scrollWidth>innerWidth)
                throw Error(view.game_slug+' layout '+r.width+' / '+r.height)
            const grid = wrapper.querySelector('.table-grid')
            if (grid && (grid.scrollWidth>grid.clientWidth+1 || grid.scrollHeight>grid.clientHeight+1))
                throw Error(view.game_slug+' clipped cells')
        }
        wrapper.remove()
    }""",fixture["views"])
    return page

def refresh(page):
    page.locator("#refresh").click()

def play(page, index):
    expect(page.locator(".table-side")).to_contain_text("Your turn")
    page.locator(".table-cell").nth(index).click()
    expect(page.locator(".table-cell").nth(index)).to_have_text("X" if page==a else "O")

try:
    with sync_playwright() as pw:
        browser=pw.chromium.launch(executable_path=os.getenv("AMUSLATE_CHROME") or None)
        a=account(browser,0,1280)
        b=account(browser,1,390)
        a.locator("#player-field select").select_option(label="Beta User 2")
        a.locator("#game-field select").select_option("tictactoe")
        a.locator("#invite-form button").click()
        expect(a.locator(".online-tables")).to_contain_text("Sent")
        refresh(b)
        b.get_by_role("button",name="Accept",exact=True).click()
        expect(b.locator(".table-side")).to_contain_text("Waiting")
        refresh(a)
        a.get_by_role("button",name="Resume",exact=True).click()
        expect(a.locator("#haptics-toggle")).to_be_hidden()
        b.locator("#haptics-toggle").click()
        expect(b.locator("#haptics-toggle")).to_contain_text("OFF")
        assert a.evaluate("turnAlerts.length") == 0
        b.locator(".online-tables input[type=checkbox]").check()
        play(a,0)
        b.reload()
        expect(b.locator("#haptics-toggle")).to_contain_text("OFF")
        expect(b.locator(".online-tables input[type=checkbox]")).to_be_checked()
        # The preference loads before the asynchronous list and board requests.
        expect(b.locator(".table-side")).to_contain_text("Your turn")
        assert b.evaluate("turnAlerts") == ["Your turn · Tic-Tac-Toe"]
        b.locator(".online-tables input[type=checkbox]").uncheck()
        play(b,3)
        a.context.set_offline(True)
        a.context.set_offline(False)
        play(a,1)
        refresh(b)
        play(b,4)
        assert len(b.evaluate("turnAlerts")) == 1
        refresh(a)
        play(a,2)
        expect(a.locator(".table-side")).to_contain_text("You won")
        refresh(b)
        expect(b.locator(".table-side")).to_contain_text("You lost")
        # Seat two opens the rest on a touch viewport. Seed invitations via
        # the same service, then submit through the actual browser controls.
        desktop, phone = fixture["ids"]
        games = {}
        for view in fixture["views"]:
            slug = view["game_slug"]
            if slug == "tictactoe":
                continue
            match = str(uuid.uuid4())
            games[slug] = match
            table(phone, dict(action="invite", id=match, game_slug=slug, player="Beta User 1"))
            table(desktop, dict(action="accept", id=match, version=0))
        refresh(b)
        expect(b.locator(".online-tables [data-match]")).to_have_count(23)
        for slug, match in games.items():
            b.locator(f'[data-match="{match}"] button').click()
            expect(b.locator(".table-frame")).to_have_attribute("data-game",slug)
            action = next(x for x in snapshots[1]["actions"] if not x.get("hint") and x["id"] != "Fold")
            if action["cells"]:
                for index in action["cells"]:
                    b.locator(".table-cell").nth(index).click()
            else:
                b.locator(".table-actions").get_by_role("button",name=action["id"],exact=True).click()
            expect(b.locator(".table-frame")).to_have_attribute("data-version","2")
            assert table(desktop,dict(action="read",id=match))["version"] == 2
            print(slug, "touch submission confirmed",flush=True)
        assert not errors, errors
        browser.close()
        print("Two accounts, 46 layouts, persisted turns and completion passed")
finally:
    service.terminate()
    server.shutdown()
