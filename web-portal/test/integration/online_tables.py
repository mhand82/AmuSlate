"""Exercise real table commands and SQL with two isolated browser identities.
Only account services and the Edge transport are fixtures.
"""
import base64
import json
import os
import subprocess
import threading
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

def account(browser, i, width):
    context = browser.new_context(viewport={"width":width, "height":840}, has_touch=i == 1, is_mobile=i == 1)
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
            print(json.dumps(dict(actor=uid,body=req.post_data_json)),file=service.stdin,flush=True)
            data[name] = json.loads(service.stdout.readline())
            assert data[name] is not None, req.post_data_json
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
        play(a,0)
        b.reload()
        expect(b.locator("#haptics-toggle")).to_contain_text("OFF")
        play(b,3)
        a.context.set_offline(True)
        a.context.set_offline(False)
        play(a,1)
        refresh(b)
        play(b,4)
        refresh(a)
        play(a,2)
        expect(a.locator(".table-side")).to_contain_text("You won")
        refresh(b)
        expect(b.locator(".table-side")).to_contain_text("You lost")
        assert not errors, errors
        browser.close()
        print("Two accounts, 46 layouts, persisted turns and completion passed")
finally:
    service.terminate()
    server.shutdown()
