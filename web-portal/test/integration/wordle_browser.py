"""Exercise duplicate clues, position hints, and six-guess settlement in the offline puzzle."""
import shutil
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("wordle_v1.html")
    with sync_playwright() as pw:
        page = pw.chromium.launch(executable_path=shutil.which("google-chrome")).new_page()
        page.goto(game.resolve().as_uri())
        page.get_by_role("button", name="Hard Mode", exact=True).click()
        page.get_by_role("button", name="Start Wordle").click()
        page.evaluate("target = 'LEVEL'")
        status = page.locator("#status-banner")

        def submit(word):
            for ch in word:
                page.get_by_role("button", name=ch, exact=True).click()
            page.get_by_role("button", name="ENTER", exact=True).click()

        submit("LEECH")
        expect(status).to_have_text("5 tries remaining.")
        submit("LEMON")
        expect(status).to_contain_text("at least 2", timeout=1000)
        assert page.evaluate("guesses.length") == 1
        hint = page.get_by_role("button", name="Letter Hint", exact=False)
        hint.click()
        expect(status).to_contain_text('Letter #3 is "V"')
        hint.click()
        expect(status).to_contain_text('Letter #4 is "E"')
        for _ in range(5):
            page.get_by_role("button", name="DEL", exact=False).click()
        submit("LEVEL")
        expect(page.locator("#go-title")).to_have_text("Solved in 2/6!")
        expect(page.locator("#go-hints")).to_have_text("2")
        page.reload()
        page.get_by_role("button", name="Start Wordle").click()
        page.evaluate("target = 'LEVEL'")
        for _ in range(6):
            submit("BRAIN")
        expect(page.locator("#go-header")).to_have_text("Out of Tries")
        expect(page.locator("#go-sub")).to_have_text("Target word: LEVEL")


if __name__ == "__main__":
    main()
