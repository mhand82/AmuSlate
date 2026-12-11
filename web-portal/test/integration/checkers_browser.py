"""Replay an independently generated American checkers game with forced captures."""
import shutil
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("checkers_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 390, "height": 844})
        page.goto(game.resolve().as_uri())

        def press(name):
            page.get_by_role("button", name=name, exact=True).click()

        def move(*squares):
            for square in squares:
                page.locator(".csq.dark").nth(square-1).click()

        def undo():
            press("UNDO MOVE")
            press("CONFIRM")

        press("TWO-PLAYER")
        press("START MATCH")
        for pair in [(24,20),(10,15),(27,24),(6,10),(23,18),(15,19)]:
            move(*pair)
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        before = page.locator("#countTxt").inner_text()
        move(24,15,6)
        expect(page.locator("#countTxt")).to_have_text("DARK: 12 | LIGHT: 10")
        undo()
        expect(page.locator("#countTxt")).to_have_text(before, timeout=1000)
        # With a capture available, a different piece cannot make an ordinary step.
        move(22,17)
        expect(page.locator("#turnTxt")).to_have_text("DARK TO MOVE")
        move(24,15,6)
        for pair in [(1,10),(26,23),(10,14),(31,27),(7,10),(23,19),(14,23),
                     (27,18),(12,16),(19,12),(11,16),(20,11),(8,15),(18,11),
                     (2,7),(11,2)]:
            move(*pair)
        expect(page.get_by_role("button", name="Square 2, dark king", exact=True)).to_be_visible()
        for pair in [(9,13),(32,27),(3,7),(2,11),(10,15),(11,18),(13,17),
                     (21,14),(5,9),(14,5),(4,8),(12,3)]:
            move(*pair)
        expect(page.locator("#cEndTitle")).to_have_text("DARK WINS!")
        press("NEW GAME")
        page.locator("#cm-ai").click()
        press("START MATCH")
        page.get_by_role("button", name="Square 24, dark man", exact=True).press("Enter")
        page.get_by_role("button", name="Square 20, empty", exact=True).press("Enter")
        expect(page.locator("#turnTxt")).to_have_text("DARK TO MOVE")
        undo()
        expect(page.get_by_role("button", name="Square 24, dark man", exact=True)).to_be_enabled()
        expect(page.locator("#turnTxt")).to_have_text("DARK TO MOVE")
        # The left advance lets Dark capture the last light checker. Lookahead
        # should avoid it, while the beginner still picks among legal moves.
        choices = page.evaluate("""() => {
            cb=Array.from({length:8},()=>Array(8).fill(''));
            cb[2][3]='l'; cb[4][1]='d'; cturn='l'; computeMoves();
            const before=JSON.stringify(cb);
            const random=Math.random; Math.random=()=>0;
            try {
                const columns=['Beginner','Pro','Master'].map(tier=>{
                    csub=tier; return chooseLightMove().tc;
                });
                return {columns, unchanged:JSON.stringify(cb)===before};
            } finally { Math.random=random; }
        }""")
        assert choices == {"columns":[2,4,4],"unchanged":True}
        # The third occurrence counts whole turns with the same side to move.
        page.evaluate("""() => {
            cb=Array.from({length:8},()=>Array(8).fill(''));
            cb[0][1]='D'; cb[7][6]='L'; cturn='d'; cmode='2p';
            chist=[]; clog=[]; csel=null; jumping=false; computeMoves(); render();
        }""")
        for _ in range(2):
            for pair in ((1,5),(32,28),(5,1),(28,32)):
                move(*pair)
        expect(page.locator("#cEndTitle")).to_have_text("DRAW GAME!")
        expect(page.locator("#cEndDesc")).to_contain_text("three times")
        press("VIEW BOARD")
        undo()
        expect(page.locator("#turnTxt")).to_have_text("LIGHT TO MOVE")
        browser.close()


if __name__ == "__main__":
    main()
