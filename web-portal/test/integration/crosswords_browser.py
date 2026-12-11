"""Type every supplied crossword answer through the clue drawer in Chromium."""
from pathlib import Path
import shutil

from playwright.sync_api import expect, sync_playwright


PACKS = {
    "easy": [
        ["STAR", "MOON", "EARTH", "IDEA", "SNOW", "APPLE", "TIDE"],
        ["BOOK", "FROG", "WEST", "BOWL", "BIRD", "KITE", "TOWN"],
    ],
    "medium": [["PLANET", "MOCHA", "RUBLE", "PARROTS", "CHALET", "ANCHOR", "TRAVEL", "HARBOR", "EPOCH", "SOLAR"]] * 2,
    "hard": [["SPHINX", "OBELISK", "MEDUSA", "GALAXY", "DITTO", "HYBRID", "ISLAND", "KNIGHT", "LEOPARD", "IVORY"]] * 2,
}


def main():
    game, = Path("web-portal/dist").rglob("crosswords_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 320, "height": 700})
        page.goto(game.resolve().as_uri())
        for difficulty, packs in PACKS.items():
            for index, words in enumerate(packs):
                page.locator(f'[data-grp="diff"][data-val="{difficulty}"]').click()
                page.get_by_role("button", name=f"Pack #{index + 1}", exact=True).click()
                page.get_by_role("button", name="Overwrite Squares").click()
                page.get_by_role("button", name="Start Crossword").click()
                assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
                clues = page.locator("button.clue-item")
                expect(clues).to_have_count(len(words))
                for i, word in enumerate(words):
                    clues.nth(i).press("Enter")
                    if i == 0:
                        page.keyboard.type("Z")
                        page.get_by_role("button", name="Check Word", exact=False).click()
                        expect(page.locator(".cw-tile.wrong")).to_have_count(1)
                        page.keyboard.press("Backspace")
                        page.get_by_role("button", name="Reveal Tile", exact=False).click()
                        page.get_by_role("button", name="Reveal Tile", exact=False).click()
                        expect(page.locator(".slot-box").first).to_have_text(word[0])
                        page.keyboard.press("Escape")
                        expect(clues.first).to_be_focused()
                        clues.first.press("Enter")
                    page.keyboard.type(word)
                expect(page.get_by_text("Crossword Solved!")).to_be_visible()
                expect(page.locator("#go-words")).to_have_text(str(len(words)))
                expect(page.locator("#go-hints")).to_have_text("1")
                expect(page.locator(".clue-item.solved")).to_have_count(len(words))
                page.get_by_role("button", name="Main Menu").click()
        browser.close()


if __name__ == "__main__":
    main()
