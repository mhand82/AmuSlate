"""Play complete Gomoku transcripts through the built page."""
import shutil
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("gomoku_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 390, "height": 844})
        page.goto(game.resolve().as_uri())
        def press(name):
            page.get_by_role("button", name=name, exact=True).click()

        press("2P")
        page.locator("#gms13").click()
        press("START MATCH")
        # Alternating paired columns reverse on every row. Neither color can form five.
        seats = [[], []]
        for r in range(13):
            for c in range(13):
                seats[(r + c // 2) % 2].append(r * 13 + c)
        moves = [seats[i % 2][i // 2] for i in range(169)]
        def play(moves):
            page.evaluate("""moves => {
                for (const move of moves) document.querySelectorAll('.gom-pt')[move].click();
            }""", moves)
        play(moves)
        expect(page.locator("#gomEndTitle")).to_have_text("DRAW GAME!", timeout=1000)
        expect(page.locator(".gom-stone")).to_have_count(169)
        press("NEW GAME")

        # Black bridges two runs into a six. Only the standard rules award the win.
        bridge = [0, 26, 1, 28, 2, 30, 4, 32, 5, 34, 3]
        for exact in (False, True):
            if exact:
                press("EXACT 5")
            press("START MATCH")
            play(bridge)
            if exact:
                expect(page.locator("#gomTurn")).to_have_text("WHITE TO MOVE")
                expect(page.locator("#endModal")).to_be_hidden()
            else:
                expect(page.locator("#gomEndTitle")).to_have_text("BLACK WINS!")
                press("NEW GAME")

        press("NEW / SETUP")
        press("1P VS AI")
        press("START MATCH")
        page.get_by_role("button", name="Row 1, column 1, empty", exact=True).press("Enter")
        expect(page.locator(".gom-stone")).to_have_count(2)
        press("UNDO MOVE")
        press("CONFIRM")
        expect(page.locator(".gom-stone")).to_have_count(0)
        expect(page.locator("#gomTurn")).to_have_text("BLACK TO MOVE")
        browser.close()


if __name__ == "__main__":
    main()
