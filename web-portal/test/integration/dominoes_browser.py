"""Play Draw, Block and All Fives domino positions with Chromium controls."""
import shutil
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("dominoes_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 320, "height": 700})
        page.clock.install(time="2026-01-01T10:00:00Z")
        page.clock.pause_at("2026-01-01T10:01:00Z")
        page.goto(game.resolve().as_uri())

        def button(name):
            return page.get_by_role("button", name=name, exact=True)

        def position(train, human, ai, stock):
            page.evaluate("""([train,human,ai,stock]) => {
                chain=train; players[0].hand=human; players[1].hand=ai;
                boneyard=stock; render();
            }""", [train, human, ai, stock])

        def start(variant, mode):
            page.locator("#modal-setup").get_by_role("button", name=variant, exact=True).click()
            button(mode).click()
            button("START MATCH").click()

        def play(tile, end):
            button(tile).focus()
            page.keyboard.press("Enter")
            button("PLAY " + end).click()

        summary = page.locator("#gameover-summary")
        start("DRAW", "1P VS AI")
        expect(page.locator("#dom-hand button")).to_have_count(7)
        expect(button("DRAW")).to_be_disabled()
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        assert page.locator("#dom-hand button").first.bounding_box()["width"] >= 44
        # Draw until a legal tile appears. Both seats must then play it.
        position([[1,2]], [[4,4]], [[5,5]], [[2,5],[4,6],[0,1],[6,6]])
        button("DRAW").click()
        button("DRAW").click()
        expect(button("DRAW")).to_be_disabled()
        play("0 and 1", "LEFT")
        expect(page.locator("#dom-hand button")).to_have_count(0)
        expect(button("DRAW")).to_be_disabled()
        page.clock.run_for(425)
        expect(page.locator("#dom-status")).to_contain_text("ENDS: [0 | 5] · BONEYARD: 0")
        assert page.evaluate("players[1].hand") == [[5,5],[4,6]]
        # A restart cancels the pending AI turn.
        position([[1,2]], [[2,3],[0,0]], [[3,3]], [])
        play("2 and 3", "RIGHT")
        button("NEW / SETUP").click()
        start("ALL FIVES", "1P VS AI")
        page.clock.run_for(500)
        expect(page.locator("#dom-hand button")).to_have_count(7)
        position([], [[5,5],[1,2]], [[0,5]], [])
        play("5 and 5", "LEFT")
        expect(page.locator("#dom-status")).to_contain_text("SCORE 10-0")
        page.clock.run_for(500)
        expect(summary).to_contain_text("AI · OPPONENT dominoed")
        expect(page.locator("#dom-status")).to_contain_text("SCORE 10-10")
        expect(page.locator("#dom-chain .dom-tile")).to_have_count(2)
        button("MAIN MENU").click()

        for other, result in [([2,3], "PLAYER 1 wins"), ([1,2], "Draw")]:
            start("BLOCK", "2P PASS & PLAY")
            position([[6,6]], [[0,3]], [other], [[4,6]])
            button("PASS").click()
            expect(page.locator("#dom-hand button")).to_have_count(0)
            expect(button("TAP TO REVEAL RACK")).to_be_focused()
            button("TAP TO REVEAL RACK").press("Enter")
            expect(page.locator("#dom-hand button")).to_be_focused()
            button("PASS").click()
            expect(summary).to_contain_text(result)
            expect(page.locator("#dom-hand button")).to_have_count(0)
            button("MAIN MENU").click()
        start("DRAW", "2P PASS & PLAY")
        position([[3,6]], [[1,3]], [[4,4]], [])
        button("1 and 3").click()
        expect(button("PLAY RIGHT")).to_be_disabled()
        button("PLAY LEFT").click()
        expect(summary).to_contain_text("PLAYER 1 dominoed")
        browser.close()


if __name__ == "__main__":
    main()
