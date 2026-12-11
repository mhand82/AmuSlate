"""Check seat ownership, sealed cups, challenges and elimination with deterministic dice."""
import shutil
from pathlib import Path
from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("liars_dice_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width":390,"height":844})
        page.clock.install(time="2026-01-01T10:00:00Z")
        page.clock.pause_at("2026-01-01T10:01:00Z")
        page.goto(game.resolve().as_uri())
        page.evaluate("Math.random = () => 0")  # Every die is a one.
        def button(name):
            return page.get_by_role("button", name=name, exact=True)
        bid = button("RAISE BID")
        call = button("CALL LIAR!")
        reveal = button("TAP TO REVEAL CUP")
        dice = page.locator("#my-cup .cup-die")
        button("START MATCH").click()
        bid.click()
        expect(dice).to_have_count(0, timeout=1000)
        expect(call).to_be_disabled()
        expect(bid).to_be_disabled()
        page.clock.run_for(1400)
        expect(dice).to_have_count(5)
        expect(call).to_be_enabled()
        # Restart while an AI response is pending.
        call.click()
        bid.click()
        button("NEW / SETUP").click()
        button("2P PASS & PLAY").click()
        page.locator("#p1-name-input").fill("A <B> C")
        button("START MATCH").click()
        page.clock.run_for(800)
        expect(page.locator("#cur-bid-display")).to_contain_text("NO BID YET")
        expect(page.locator("#ld-seats")).to_contain_text("A <B> C: 5 DICE")
        for remaining in (4,3,2,1,0):
            bid.click()
            expect(dice).to_have_count(0)
            expect(reveal).to_be_visible()
            reveal.click()
            expect(dice).to_have_count(remaining + 1)
            expect(bid).to_be_disabled()  # Matching the current bid is illegal.
            call.click()
            expect(page.locator("#ld-seats")).to_contain_text(f"PLAYER 2: {remaining} DICE")
            if remaining:
                expect(dice).to_have_count(0)
                reveal.click()
        expect(page.locator("#gameover-summary")).to_contain_text("A <B> C is the last cup standing")
        button("MAIN MENU").click()
        page.locator("#wild-ones-opt").click()
        button("START MATCH").click()
        bid.click()
        reveal.click()
        call.click()
        expect(page.locator("#ld-seats")).to_contain_text("A <B> C: 4 DICE")
        browser.close()


if __name__ == "__main__":
    main()
