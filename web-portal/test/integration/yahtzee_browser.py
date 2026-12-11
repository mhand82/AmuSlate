"""Play a complete solo scorecard with deterministic dice through the normal controls."""
import shutil
from pathlib import Path
from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("yahtzee_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width":390, "height":844})
        page.goto(game.resolve().as_uri())
        def hand(dice):
            page.evaluate("dice => Math.random = () => (dice.shift() - 0.5) / 6", dice)
        def row(label):
            return page.locator(".sc-row").filter(has=page.get_by_text(label, exact=True))
        scores = [
            ("Yahtzee", [6]*5, 50), ("Aces", [1]*5, 5),
            ("Twos", [2,2,2,1,1], 6), ("Threes", [3,3,3,1,1], 9),
            ("Fours", [4,4,4,1,1], 12), ("Fives", [5,5,5,1,1], 15),
            ("Sixes", [6,6,6,1,1], 18), ("3 of a Kind", [6,6,6,1,2], 21),
            ("4 of a Kind", [4,4,4,4,1], 17), ("Full House", [1,1,2,2,2], 25),
            ("Sm Straight", [1,2,2,3,4], 30), ("Lg Straight", [2,3,4,5,6], 40),
            ("Chance", [2,3,4,5,6], 20),
        ]
        hand(scores[0][1])
        page.get_by_role("button", name="START MATCH").click()
        for i, (label, dice, points) in enumerate(scores):
            if label == "Aces":
                for die in page.locator(".die-btn").all():
                    die.click()
                roll = page.get_by_role("button", name="ROLL DICE")
                roll.click()
                roll.click()
                expect(roll).to_be_disabled()
                expect(row("GRAND TOTAL")).to_have_text("GRAND TOTAL50", timeout=1000)
            expect(row(label)).to_contain_text(f"[{points}]")
            if i + 1 < len(scores):
                hand(scores[i+1][1])
            row(label).press("Enter")
            expect(row(label)).to_be_disabled()
            expect(row(label)).to_have_text(label + str(points))
            if label == "Aces":
                expect(row("GRAND TOTAL")).to_have_text("GRAND TOTAL155")
        expect(row("UPPER SUBTOTAL (/63)")).to_contain_text("65 (+35)")
        expect(row("GRAND TOTAL")).to_have_text("GRAND TOTAL403")
        expect(page.locator("#gameover-summary")).to_contain_text("403 total points")
        browser.close()


if __name__ == "__main__":
    main()
