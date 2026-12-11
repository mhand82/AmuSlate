"""Exercise the built player catalog and offline game controls in a phone-size browser."""
import shutil
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from threading import Thread

from playwright.sync_api import expect, sync_playwright


def main():
    handler = partial(SimpleHTTPRequestHandler, directory="web-portal/dist")
    with ThreadingHTTPServer(("127.0.0.1", 0), handler) as server, sync_playwright() as pw:
        Thread(target=server.serve_forever, daemon=True).start()
        root = f"http://127.0.0.1:{server.server_port}"
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 390, "height": 844})
        errors = []
        page.on("pageerror", lambda error: errors.append((page.url, str(error))))
        page.goto(root + "/player.html")
        links = page.locator(".game-shelf a").evaluate_all("(links) => links.map(link => link.href)")
        assert len(links) == len(set(links)) == 29
        expect(page.locator(".console-shelf li:visible")).to_have_count(6)
        page.get_by_role("button", name="Next", exact=True).click()
        expect(page.locator("#library-count")).to_have_text("Page 2 of 5")
        page.get_by_role("button", name="Daily puzzles", exact=True).click()
        expect(page.locator(".console-shelf li:visible")).to_have_count(5)
        page.get_by_role("button", name="Sudoku favorite on this browser").click()
        page.get_by_role("button", name="Favorites", exact=True).click()
        expect(page.locator(".console-shelf li:visible")).to_have_count(1)
        page.reload()
        expect(page.get_by_role("link", name="Sudoku", exact=True)).to_be_visible()
        page.get_by_role("button", name="Sudoku favorite on this browser").click()
        expect(page.locator("#library-count")).to_have_text("No favorites yet")
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        for link in links:
            assert page.goto(link).status == 200
            assert page.title().strip()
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
        assert not errors, errors
        browser.close()
        server.shutdown()


if __name__ == "__main__":
    main()
