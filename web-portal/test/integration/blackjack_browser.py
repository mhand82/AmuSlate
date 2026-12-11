"""Score deterministic six-deck blackjack hands through the preview controls."""
import shutil
from pathlib import Path
from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("blackjack_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 320, "height": 568,})
        page.goto(game.resolve().as_uri())

        def press(label):
            page.get_by_role("button", name=label, exact=True).click()

        def hand(cards, action, amount):
            # Six-deck shoe consumes player, player, dealer, dealer, then any draws.
            page.evaluate("""cards => {shoe=buildShoe().concat(cards.reverse().map(r=>({s:'H',r})));}""", cards)
            press("DEAL")
            if action:
                expect(page.locator("#dealer-cards .back")).to_have_count(1)
                press(action)
            expect(page.locator("#player-label")).to_contain_text(f"BANK: ${amount} ·", timeout=1000)
            expect(page.locator("#dealer-cards .back")).to_have_count(0)
            expect(page.locator("#hit-btn")).to_be_disabled()

        press("START MATCH")
        hand(["10","8","10","9"], "STAND", "475")
        hand(["10","6","9","7","K"], "HIT", "450")
        hand(["A","K","A","Q"], None, "450")
        hand(["9","8","A","K"], None, "425")
        hand(["A","K","10","6"], None, "462.50")
        hand(["10","8","A","6","4"], "STAND", "487.50")
        hand(["5","6","9","8","10"], "DOUBLE", "537.50")
        press("NEW / SETUP")
        press("BLACKJACK 6:5")
        press("HIT SOFT 17")
        press("START MATCH")
        hand(["A","J","9","8"], None, "530")
        hand(["10","8","A","6","4"], "STAND", "505")
        hand(["10","8","10","7","4"], "STAND", "530")
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        page.evaluate("bank=25; bet=25; render()")
        hand(["10","8","10","9"], "STAND", "0")
        expect(page.locator("#modal-gameover")).to_be_visible()
        expect(page.locator("#deal-btn")).to_be_disabled()
        browser.close()


if __name__ == "__main__":
    main()
