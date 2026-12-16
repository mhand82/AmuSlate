"""Two isolated browsers with a local room relay. No live accounts or requests."""
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from threading import Thread
import os
import re

from playwright.sync_api import sync_playwright, expect

dist = Path(__file__).resolve().parents[2] / "dist"
frames = {}


def relay(route):
    frame = route.request.post_data_json["p_frame"]
    room, seat = frame[:12], int(frame[12])
    assert len(frame.encode()) <= 250
    frames[room, seat] = frame
    route.fulfill(json=frames.get((room, 1 - seat), ""), headers={"Access-Control-Allow-Origin": "*"})


def player(browser, root, name):
    page = browser.new_page(viewport={"width": 390, "height": 844})
    page.set_default_timeout(10000)
    page.route("**/assets/preview-services.json", lambda r: r.fulfill(json={
        "origin": "https://rooms.invalid", "inviteOnly": True, "key": "sb_publishable_fixture"
    }))
    page.route("https://rooms.invalid/rest/v1/rpc/tidebreak_exchange", relay)
    page.goto(root + "/assets/preview-services.json")
    page.evaluate("""async name => {
        const {browserSession} = await import('/assets/browser-session.mjs');
        const store = browserSession({origin:'https://rooms.invalid'},()=>null,()=>{});
        await store.save({accountId:name,accessToken:name,refreshToken:name,email:name+'@example.invalid'});
    }""", name)
    page.goto(root + "/assets/games/tidebreak.html")
    return page


with ThreadingHTTPServer(("127.0.0.1", 0), partial(SimpleHTTPRequestHandler, directory=str(dist))) as server, sync_playwright() as pw:
    Thread(target=server.serve_forever, daemon=True).start()
    origin = f"http://127.0.0.1:{server.server_port}"
    browser = pw.chromium.launch(executable_path=os.environ.get("AMUSLATE_CHROME"))
    host = player(browser, origin, "host")
    guest = player(browser, origin, "guest")
    host.get_by_text("Create online room", exact=True).click()
    expect(host.locator("#link")).to_have_text(re.compile(r"Waiting [A-F0-9]{12}"))
    code = host.locator("#link").inner_text().split()[-1]
    guest.get_by_label("Room code").fill(code)
    guest.get_by_text("Join room", exact=True).click()
    for page in (host, guest):
        expect(page.locator("#link")).to_have_text("Linked " + code)
        page.get_by_text("Shuffle", exact=True).click()
        page.get_by_text("Lock fleet", exact=True).click()
    for page in (host, guest):
        expect(page.locator("#action")).to_have_text("Select a square", timeout=10000)
        page.locator("#sea button").first.click()
        page.locator("#action").click()
    expect(host.locator("#action")).to_have_text("Select a square", timeout=10000)
    browser.close()
    server.shutdown()
