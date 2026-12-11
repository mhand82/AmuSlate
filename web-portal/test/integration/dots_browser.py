"""Dots and Boxes decision-point undo, setup isolation and two-box scoring."""
import random
import shutil
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("dots_and_boxes_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 390, "height": 844})
        page.goto(game.resolve().as_uri())

        def press(name):
            page.get_by_role("button", name=name, exact=True).click()

        def undo():
            press("UNDO LINE")
            press("CONFIRM")

        press("START MATCH")
        page.locator(".dab-h").first.click()
        expect(page.locator(".drawn")).to_have_count(2)
        undo()
        expect(page.locator("#dabTurn")).to_have_text("P1 TO DRAW")
        expect(page.locator(".drawn")).to_have_count(0)

        press("NEW / SETUP")
        press("6×6")
        press("TWO-PLAYER")
        press("CANCEL")
        page.get_by_role("button", name="Horizontal row 1, column 1", exact=True).press("Enter")
        expect(page.locator(".drawn")).to_have_count(2)
        expect(page.locator(".dab-box")).to_have_count(16)

        press("NEW / SETUP")
        press("4×4")
        press("TWO-PLAYER")
        press("START MATCH")

        def edge(direction, row, col):
            page.get_by_role("button", name=f"{direction} row {row}, column {col}", exact=True).press("Enter")

        # Complete two adjacent boxes with their common vertical edge.
        for row in (1, 2):
            for col in (1, 2):
                edge("Horizontal", row, col)
        for col in (1, 3, 2):
            edge("Vertical", 1, col)
        expect(page.locator("#dabScore")).to_have_text("P1: 2 | P2/AI: 0")
        expect(page.locator("#dabTurn")).to_have_text("P1 TO DRAW")
        undo()
        expect(page.locator("#dabScore")).to_have_text("P1: 0 | P2/AI: 0")
        expect(page.locator("#dabTurn")).to_have_text("P1 TO DRAW")
        # Play three complete seeded edge orders with independently scored outcomes.
        for seed, title, score in [
            (0, "PLAYER 2 WINS!", "P1: 4 | P2/AI: 12"),
            (1, "PLAYER 1 WINS!", "P1: 9 | P2/AI: 7"),
            (7, "TIE GAME!", "P1: 8 | P2/AI: 8"),
        ]:
            press("NEW / SETUP")
            press("START MATCH")
            edges = [("Horizontal", r, c) for r in range(1, 6) for c in range(1, 5)]
            edges += [("Vertical", r, c) for r in range(1, 5) for c in range(1, 6)]
            random.Random(seed).shuffle(edges)
            for direction, row, col in edges:
                edge(direction, row, col)
            expect(page.locator("#dabEndTitle")).to_have_text(title)
            expect(page.locator("#dabScore")).to_have_text(score)
            expect(page.locator("#dabBoard button:enabled")).to_have_count(0)
            press("VIEW BOARD")
        browser.close()


if __name__ == "__main__":
    main()
