"""Exercise the built player catalog and offline game controls in a phone-size browser."""
import shutil
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from threading import Thread

from playwright.sync_api import expect, sync_playwright


def play_othello(page, url):
    page.goto(url)
    page.get_by_role("button", name="START MATCH").click()
    page.get_by_role("button", name="D3, empty", exact=True).press("Enter")
    expect(page.get_by_role("status")).to_have_text("BLACK TO MOVE")
    expect(page.locator("#othScore")).to_have_text("BLACK: 3 | WHITE: 3")
    page.get_by_role("button", name="UNDO MOVE", exact=True).click()
    page.get_by_role("button", name="CONFIRM", exact=True).click()
    expect(page.locator("#othScore")).to_have_text("BLACK: 2 | WHITE: 2")
    expect(page.get_by_role("button", name="D3, empty")).to_be_enabled()


def play_chess(page, url):
    page.goto(url)
    page.get_by_role("button", name="TWO-PLAYER").click()
    page.get_by_role("button", name="START MATCH").click()

    def move(source, target):
        page.locator(f'[data-square="{source}"]').click()
        page.locator(f'[data-square="{target}"]').click()

    for pair in ("e2e4", "e7e5", "g1f3", "b8c6", "f1c4", "g8f6", "e1g1"):
        move(pair[:2], pair[2:])
    expect(page.get_by_role("button", name="g1, white king")).to_be_visible()
    expect(page.get_by_role("button", name="f1, white rook")).to_be_visible()
    page.get_by_role("button", name="UNDO MOVE", exact=True).click()
    page.get_by_role("button", name="CONFIRM UNDO", exact=True).click()
    expect(page.get_by_role("button", name="h1, white rook")).to_be_visible()
    move("e1","g1")
    expect(page.get_by_role("button", name="g1, white king")).to_be_visible()

    page.get_by_role("button", name="NEW / SETUP").click()
    page.get_by_role("button", name="START MATCH").click()
    for pair in ("f2f3", "e7e5", "g2g4", "d8h4"):
        move(pair[:2], pair[2:])
    expect(page.locator("#endTitle")).to_have_text("CHECKMATE!")
    expect(page.locator("#endDesc")).to_have_text("Black wins the match.")


def play_uno(page, url):
    page.goto(url)
    page.get_by_role("button", name="PASS & PLAY").click()
    page.locator("#p1-name-input").fill("A <B> C")
    page.locator("#opt-drawuntil").click()
    page.get_by_role("button", name="START MATCH").click()
    expect(page.locator("#opp-row")).to_contain_text("A <B> C")
    # Deal a repeatable hand, then exercise the normal player controls.
    page.evaluate("""() => {
      const card=(color,val)=>({color,val});
      players[0].hand=[card('red','+2'),card('green','3'),card('blue','4'),card('yellow','5')];
      players[1].hand=[card('wild','+4'),card('red','1'),card('red','2'),card('red','3')];
      discard=[card('red','9')]; activeColor='red';
      deck=Array.from({length:8},()=>card('yellow','0')); renderAll();
    }""")
    page.get_by_role("button", name="red +2", exact=True).press("Enter")
    expect(page.locator("#hand-cards button")).to_have_count(0)
    page.get_by_role("button", name="TAP TO REVEAL HAND").click()
    expect(page.locator("#turn-banner")).to_contain_text("STACK OR DRAW 2")
    page.get_by_role("button", name="wild +4", exact=True).click()
    page.locator("#modal-wild").get_by_role("button", name="GREEN", exact=False).click()
    page.get_by_role("button", name="TAP TO REVEAL HAND").click()
    expect(page.locator("#turn-banner")).to_contain_text("STACK OR DRAW 6")
    page.get_by_role("button", name="DRAW CARD", exact=True).click()
    expect(page.locator("#opp-row")).to_contain_text("A <B> C: 9 CARDS")
    page.get_by_role("button", name="TAP TO REVEAL HAND").click()
    page.evaluate("""() => {
      deck=[{color:'green',val:'7'},{color:'blue',val:'3'}];
      discard=[{color:'green',val:'1'}]; activeColor='green'; renderAll();
    }""")
    page.get_by_role("button", name="DRAW CARD", exact=True).click()
    expect(page.get_by_role("button", name="green 7", exact=True)).to_be_visible()
    assert page.evaluate("deck.length") == 0
    page.get_by_role("button", name="green 7", exact=True).click()
    page.get_by_role("button", name="TAP TO REVEAL HAND").click()
    page.evaluate("""() => {
      players[turn].hand=[{color:'green',val:'8'}]; renderAll();
    }""")
    page.get_by_role("button", name="green 8", exact=True).click()
    expect(page.locator("#gameover-summary")).to_contain_text("won the UNO match")
    expect(page.locator("#hand-cards button")).to_have_count(0)


def assert_console_fit(page, link):
    # Measure the rendered surface rather than just its declared CSS dimensions.
    # The three export families have two outer IDs and the puzzles also have an
    # inner screen. Resize without reloading to exercise the original fit hooks.
    for width, height in ((320, 568), (390, 844), (568, 320), (844, 390), (800, 480), (1280, 800)):
        page.set_viewport_size({"width": width, "height": height})
        assert page.locator('link[href$="/phone.css"],link[href="dice-phone.css"]').count() == 0, link
        # Portrait stacks controls. Check the expected logical size independently
        # of the rendered box and retain the native landscape contract.
        stacked = width < 800 and height > width
        if not stacked:
            logical = [800, 480]
        elif '/group-1/games/' in link:
            logical = [480, 840]
        else:
            logical = [688, 1240 if link.endswith('/yahtzee_v1.html') else 810]
        page.wait_for_function("""([w,h]) => {
            const outer = document.querySelector('#amuslate-viewport,#viewport-wrap');
            const screen = document.querySelector('#screen') || outer;
            if (!outer || !screen || outer.offsetWidth !== w || outer.offsetHeight !== h
                || screen.offsetWidth !== w || screen.offsetHeight !== h) return false;
            const rect = screen.getBoundingClientRect();
            const wrap = outer.getBoundingClientRect();
            const compact = innerWidth < 800 || innerHeight < 480;
            const side = compact && innerWidth >= innerHeight * 5/3 + 100;
            const availableWidth = innerWidth - (side ? 100 : 0);
            const availableHeight = innerHeight - 48;
            const fit = Math.min(availableWidth / w, availableHeight / h, 2);
            return Math.abs(rect.width - w*fit) < 1 && Math.abs(rect.height - h*fit) < 1
                && Math.abs(rect.width/w - rect.height/h) < .002
                && Math.abs(wrap.width - rect.width) < 1 && Math.abs(wrap.height - rect.height) < 1
                && rect.left >= -1 && rect.top >= -1
                && rect.right <= availableWidth + 1 && rect.bottom <= availableHeight + 1
                && Math.abs(rect.left + rect.right - availableWidth) < 2
                && Math.abs(rect.top + rect.bottom - availableHeight) < 2;
        }""", arg=logical, timeout=3000)
        if link.endswith("/dots_and_boxes_v1.html"):
            # The inner grid must stay at native logical dimensions even after
            # a move triggers a redraw at a different physical viewport size.
            tracks = page.evaluate("""() => {
                renderDab();
                const expected = Math.floor((340 - (dabN + 1) * 10) / dabN);
                return {
                    expected: Array.from({length: 2*dabN+1}, (_, i) =>
                        i % 2 ? expected + 'px' : '10px').join(' '),
                    columns: document.getElementById('dabBoard').style.gridTemplateColumns,
                    rows: document.getElementById('dabBoard').style.gridTemplateRows
                };
            }""")
            assert tracks["columns"] == tracks["rows"] == tracks["expected"], (link, width, height, tracks)
    page.set_viewport_size({"width": 320, "height": 568})


def main():
    handler = partial(SimpleHTTPRequestHandler, directory="web-portal/dist")
    with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server, sync_playwright() as pw:
        Thread(target=server.serve_forever, daemon=True).start()
        root = f"http://127.0.0.1:{server.server_port}"
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 390, "height": 844})
        errors = []
        page.on("pageerror", lambda error: errors.append((page.url, str(error))))
        page.on("dialog", lambda dialog: dialog.accept() if dialog.message.startswith("Start a new game") else dialog.dismiss())
        page.goto(root + "/player.html")
        links = page.locator(".game-shelf a").evaluate_all("(links) => links.map(link => link.href)")
        assert len(links) == len(set(links)) == 31
        expect(page.locator(".console-shelf li:visible")).to_have_count(31)
        expect(page.locator(".library-group h2:visible")).to_have_text(["Grid & strategy","Cards, tiles & dice","Daily puzzles"])
        expect(page.locator("#library-next,#library-prev,.library-pager")).to_have_count(0)
        for category, total in [("Grid & strategy",11),("Cards, tiles & dice",15),("Daily puzzles",5)]:
            page.get_by_role("button", name=category, exact=True).click()
            expect(page.locator(".library-group h2:visible")).to_have_text(category)
            expect(page.locator(".console-shelf li:visible")).to_have_count(total)
        expect(page.locator(".console-shelf li:visible")).to_have_count(5)
        page.get_by_role("button", name="Sudoku favorite on this browser").click()
        page.get_by_role("button", name="Favorites", exact=True).click()
        expect(page.locator(".console-shelf li:visible")).to_have_count(1)
        page.reload()
        expect(page.get_by_role("link", name="Sudoku", exact=True)).to_be_visible()
        page.get_by_role("button", name="Sudoku favorite on this browser").click()
        expect(page.locator(".empty-shelf")).to_contain_text("No favorites yet")
        expect(page.locator(".library-group:visible")).to_have_count(0)
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        page.set_viewport_size({"width":320,"height":700})
        for link in links:
            assert page.goto(link).status == 200
            page.wait_for_function("!document.body.inert")
            assert page.title().strip()
            expect(page.locator("#haptics-toggle,#haptics-btn,#btn-haptic-toggle")).to_be_hidden()
            if link.endswith('/moonshine-trail.html'):
                expect(page.locator('.cards button')).to_have_count(3)
                page.get_by_text('Bootlegger', exact=False).last.click()
                expect(page.get_by_text('Start run', exact=False)).to_be_visible()
                continue
            controls = page.locator(".modal-backdrop:is(.active,.open) button:visible")
            if link.endswith('/tidebreak.html'):
                controls = page.locator('dialog[open] button')
                expect(controls.first).to_be_visible()
            sizes = controls.evaluate_all("buttons => buttons.map(b => [b.getBoundingClientRect().width, b.getBoundingClientRect().height])")
            assert sizes and all(min(size) >= 44 for size in sizes), (link, sizes)
            # A correctly sized button may still be clipped or covered.
            last = controls.last
            last.scroll_into_view_if_needed()
            assert last.evaluate("""button => {
                const box=button.getBoundingClientRect();
                return button.contains(document.elementFromPoint(box.x+box.width/2,box.y+box.height/2));
            }"""), link
            page.wait_for_timeout(100)
        assert not errors, errors
        page.goto(next(link for link in links if link.endswith("/tictactoe_v1.html")))
        page.get_by_role("button", name="START MATCH").click()
        a1 = page.get_by_role("button", name="A1, empty", exact=True)
        a1.focus()
        a1.press("Enter")
        expect(page.get_by_role("status")).to_have_text("X TO MOVE")
        page.get_by_role("button", name="UNDO MOVE", exact=True).click()
        page.get_by_role("button", name="CONFIRM", exact=True).click()
        expect(a1).to_be_visible()
        expect(page.get_by_role("status")).to_have_text("X TO MOVE")
        assert page.get_by_role("button", name=", empty", exact=False).count() == 9

        page.get_by_role("button", name="NEW / SETUP").click()
        page.locator("#tm-2p").click()
        page.locator("#tv-m").click()
        page.get_by_role("button", name="START MATCH").click()
        for square in ("A1", "A2", "B1", "B2", "C1"):
            page.get_by_role("button", name=square + ", empty", exact=True).click()
        expect(page.locator("#tttEndTitle")).to_have_text("O WINS THE ROUND!")
        expect(page.locator("#tttSeries")).to_contain_text("O: 1")
        play_uno(page, next(link for link in links if link.endswith("/uno_v1.html")))
        play_chess(page, next(link for link in links if link.endswith("/chess_game.html")))
        play_othello(page, next(link for link in links if link.endswith("/othello_v1.html")))
        phone = browser.new_page(viewport={"width":320, "height":568}, is_mobile=True, has_touch=True)
        phone.on("pageerror", lambda error: errors.append((phone.url, str(error))))
        # Simulated mobile API, not a claim of physical vibration.
        phone.add_init_script("""Object.defineProperty(navigator, 'vibrate', {
            configurable: true, value: pattern => { window.lastVibration = pattern; return true; }
        });""")
        for link in links:
            phone.goto(link)
            if link.endswith('/moonshine-trail.html'):
                phone.get_by_text('Revenuer', exact=False).last.click()
                phone.get_by_text('Start run', exact=False).click()
                phone.get_by_text('Guide me', exact=True).click()
                phone.get_by_text('Talk to Mabel', exact=False).click()
                phone.locator('.guide .row button').first.click()
                phone.get_by_text('Review on trail', exact=False).click()
                expect(phone.locator('.order .on').nth(1)).to_have_text('Work Leads')
                phone.get_by_text('Map', exact=True).click()
                expect(phone.locator('.trailmap button')).to_have_count(9)
                assert phone.evaluate("document.documentElement.scrollWidth <= innerWidth")
                phone.get_by_text('‹ BACK', exact=True).click()
                expect(phone.locator('.order')).to_have_count(4)
                phone.reload()
                phone.get_by_text('RESUME', exact=False).click()
                expect(phone.locator('.order')).to_have_count(4)
                phone.get_by_text('Menu', exact=True).click()
                phone.get_by_text('Title screen', exact=True).click()
                phone.get_by_text('LIBRARY', exact=True).click()
                phone.wait_for_url('**/player.html#library')
                continue
            if link.endswith('/tidebreak.html'):
                phone.get_by_text('Play computer',exact=True).click()
                phone.get_by_text('Shuffle',exact=True).click()
                phone.get_by_text('Start battle',exact=True).click()
                expect(phone.locator('#sea button')).to_have_count(100)
                assert phone.evaluate("document.documentElement.scrollWidth <= innerWidth")
                phone.reload()
                expect(phone.locator('#action')).to_have_text('Select a square')
                phone.locator('#fresh').click()
                phone.get_by_text('Return to library',exact=True).click()
                phone.wait_for_url('**/player.html#library')
                continue
            if "/card-tile-dice/" in link:
                setup = phone.locator("#modal-setup")
                start = setup.locator(".modal-footer button").last
            elif "/group-1/games/" in link:
                setup = phone.locator("#setupModal")
                start = setup.get_by_role("button", name="START MATCH")
            else:
                setup = phone.locator("#setup-modal")
                start = setup.locator(".setup-actions .dark")
            sizes = setup.locator("button:visible").evaluate_all(
                "buttons => buttons.map(b => [b.getBoundingClientRect().width, b.getBoundingClientRect().height])")
            assert sizes and all(min(size) >= 44 for size in sizes), (link, sizes)
            start.click()
            expect(setup).to_be_hidden()
            assert_console_fit(phone, link)
            assert phone.evaluate("document.documentElement.scrollWidth <= innerWidth"), link
        toggle = phone.locator("#haptics-toggle,#haptics-btn,#btn-haptic-toggle")
        expect(toggle).to_be_visible()
        expect(toggle).to_have_text("HAPTICS: ON")
        toggle.click()
        expect(toggle).to_have_text("HAPTICS: OFF")
        phone.goto(next(link for link in links if link.endswith("/uno_v1.html")))
        expect(toggle).to_have_text("HAPTICS: OFF")
        phone.reload()
        expect(toggle).to_have_text("HAPTICS: OFF")
        phone.evaluate("window.AmuslateHaptics.effect(47)")
        assert phone.evaluate("window.lastVibration === undefined")
        expect(phone.locator("#modal-setup")).to_be_hidden()
        expect(phone.locator("#save-label")).to_contain_text("Resumed")
        toggle.click()
        expect(toggle).to_have_text("HAPTICS: ON")
        assert phone.evaluate("window.lastVibration") == 18
        assert not errors, errors
        browser.close()
        server.shutdown()


if __name__ == "__main__":
    main()
