"""Exercise both finish rules and keep delayed AI rolls inside their own match."""
import shutil
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("snakes_and_ladders_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 390, "height": 844})
        page.clock.install(time="2026-01-01T10:00:00Z")
        page.clock.pause_at("2026-01-01T10:01:00Z")
        page.goto(game.resolve().as_uri())
        button = page.get_by_role
        roll = button("button", name="ROLL DIE", exact=True)
        start = button("button", name="START MATCH")
        setup = button("button", name="NEW / SETUP")
        standings = page.locator("#snl-standings")
        def die(value):
            page.evaluate("value => Math.random = () => (value - 0.5) / 6", value)
            roll.click()

        start.click()
        for width in (320,390):
            page.set_viewport_size({"width":width,"height":700})
            rect = roll.bounding_box()
            # Check the scaled roll control in the stacked portrait layout.
            assert roll.evaluate("""b => {
                const r = b.getBoundingClientRect();
                const scale = document.getElementById('amuslate-viewport').getBoundingClientRect().width / 688;
                return b.offsetHeight >= 36 && Math.abs(r.height - b.offsetHeight * scale) < 1
                    && b.contains(document.elementFromPoint(r.x+r.width/2, r.y+r.height/2));
            }""")
            assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        die(3)
        expect(roll).to_be_disabled(timeout=1000)
        expect(standings).to_contain_text("PLAYER 1: SQ 14")
        page.clock.run_for(500)
        expect(standings).to_contain_text("AI · NORTH: SQ 14")
        die(3)
        expect(standings).to_contain_text("PLAYER 1: SQ 7")
        setup.click()
        page.locator("#p1-name-input").fill("A <B> C")
        button("button", name="2P PASS & PLAY").click()
        start.click()
        page.clock.run_for(600)
        expect(standings).to_have_text("A <B> C: SQ 1PLAYER 2: SQ 1")
        expect(page.locator("#snl-die")).to_contain_text("-")

        for exact in [True, False]:
            if not exact:
                button("button", name="MAIN MENU").click()
                button("button", name="OVERSHOOT WINS").click()
                start.click()
            for value, square in [(3,14),(6,38),(2,59),(4,81),(5,86),(6,92),(6,98)]:
                die(value)
                expect(standings).to_contain_text(f"A <B> C: SQ {square}")
                die(1)
            if exact:
                setup.click()
                button("button", name="OVERSHOOT WINS").click()
                button("button", name="CANCEL", exact=True).click()
            die(4)
            if exact:
                expect(standings).to_contain_text("A <B> C: SQ 98")
                die(1)
                die(2)
            expect(page.locator("#gameover-summary")).to_have_text("A <B> C reached square 100 first and won!")
            expect(page.locator("#roll-snl")).to_be_disabled()
        button("button", name="MAIN MENU").click()
        button("button", name="1P VS AI").click()
        start.click()
        for value in (3,6,2,4,5,6,6,2):
            die(1)
            page.evaluate("value => Math.random = () => (value - 0.5) / 6", value)
            page.clock.run_for(500)
        expect(page.locator("#gameover-summary")).to_have_text("AI · NORTH reached square 100 first and won!")
        expect(page.locator("#roll-snl")).to_be_disabled()
        browser.close()


if __name__ == "__main__":
    main()
