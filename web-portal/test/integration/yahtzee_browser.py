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
        for width in (320,390):
            page.set_viewport_size({"width":width,"height":700})
            rect = row("Aces").bounding_box()
            assert rect["width"] >= 44 and rect["height"] >= 44
            assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        for i, (label, dice, points) in enumerate(scores):
            if label == "Aces":
                for die in page.locator(".die-btn").all():
                    die.press("Space")
                    expect(die).to_be_focused()
                    expect(die).to_have_attribute("aria-pressed", "true")
                roll = page.get_by_role("button", name="ROLL DICE")
                roll.click()
                roll.click()
                expect(roll).to_be_disabled()
                expect(row("Aces")).to_be_focused()
                expect(row("GRAND TOTAL")).to_have_text("GRAND TOTAL50", timeout=1000)
            expect(row(label)).to_contain_text(f"[{points}]")
            if i + 1 < len(scores):
                hand(scores[i+1][1])
            row(label).press("Enter")
            expect(row(label)).to_be_disabled()
            if i < 12:
                expect(page.locator(".die-btn").first).to_be_focused()
            expect(row(label)).to_have_text(label + str(points))
            if label == "Aces":
                expect(row("GRAND TOTAL")).to_have_text("GRAND TOTAL155")
        expect(row("UPPER SUBTOTAL (/63)")).to_contain_text("65 (+35)")
        expect(row("GRAND TOTAL")).to_have_text("GRAND TOTAL403")
        expect(page.locator("#gameover-summary")).to_contain_text("403 total points")
        # Each scoring click consumes one AI hand, then the next human hand.
        for human, ai, outcome in [(6,1,"PLAYER 1 wins."),(1,6,"AI wins."),(6,6,"Draw.")]:
            page.get_by_role("button", name="MAIN MENU").click()
            page.get_by_role("button", name="1P VS AI").click()
            hand([human]*5)
            page.get_by_role("button", name="START MATCH").click()
            expect(page.locator("#mode-badge")).to_contain_text("1P VS AI")
            expect(page.locator("#ai-score")).to_have_text("AI: 0 points · 0/13 categories")
            for turn, (label, _, _) in enumerate(scores, 1):
                hand([ai]*5 + [human]*5)
                row(label).press("Enter")
                expect(page.locator("#ai-score")).to_contain_text(f"· {turn}/13 categories")
            totals = {1:1270, 6:1370}
            expect(page.locator("#gameover-summary")).to_have_text(
                f"{outcome} PLAYER 1: {totals[human]} · AI: {totals[ai]}")

        hand([1]*5)
        page.get_by_role("button", name="NEW GAME").click()
        # The computer keeps its pair of threes and rerolls the other three dice.
        hand([3,3,2,1,6, 3,3,3, 2,2,2,2,2])
        row("Aces").press("Enter")
        expect(page.locator("#ai-score")).to_have_text("AI: 50 points · 1/13 categories")
        expect(row("Twos")).to_contain_text("[10]")
        browser.close()


if __name__ == "__main__":
    main()
