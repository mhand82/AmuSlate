"""Exercise the uploaded twin-dice race through the same controls a player uses."""
import shutil
from pathlib import Path
from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("parcheesi_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width":320,"height":700})
        page.clock.install(time="2026-01-01T10:00:00Z")
        page.clock.pause_at("2026-01-01T10:01:00Z")
        page.goto(game.resolve().as_uri())
        def button(name):
            return page.get_by_role("button", name=name, exact=True)
        roll = button("ROLL TWIN DICE")
        enter = button("ENTER PAWN (ON 5)")
        advance = button("MOVE LEAD PAWN")
        def dice(a,b):
            page.evaluate("values=>{Math.random=()=>(values.shift()-0.5)/6}", [a,b])
        def position(south,north):
            page.evaluate("hands=>{players.forEach((p,i)=>p.pawns=hands[i]); turn=0; dice=[]; render()}", [south,north])
        def move(a,b):
            dice(a,b)
            roll.click()
            advance.click()
        button("2P PASS & PLAY").click()
        button("START MATCH").click()
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        assert roll.bounding_box()["height"] >= 44
        dice(2,3)
        roll.click()
        expect(roll).to_be_disabled(timeout=1000)
        enter.click()
        assert page.evaluate("players[0].pawns") == [1,0,0,0]
        dice(1,2)
        roll.click()  # North has no legal move.
        assert page.evaluate("turn") == 0
        position([2,0,0,0],[6,0,0,0])
        move(2,2)
        assert page.evaluate("players.map(p=>p.pawns[0])") == [26,0]
        position([1,0,0,0],[5,0,0,0])
        move(2,2)
        assert page.evaluate("players.map(p=>p.pawns[0])") == [5,5]
        position([67,7,0,0],[0,0,0,0])
        move(1,2)
        expect(page.locator("#par-status")).to_contain_text("LANE 2/7")
        assert page.evaluate("players[0].pawns") == [70,7,0,0]
        position([73,7,0,0],[0,0,0,0])
        move(1,1)
        assert page.evaluate("players[0].pawns") == [75,17,0,0]
        position([74,75,75,75],[0,0,0,0])
        dice(2,3)
        roll.click()
        assert page.evaluate("players[0].pawns[0]") == 74 and page.evaluate("turn") == 1
        position([72,75,75,75],[0,0,0,0])
        move(1,2)
        expect(page.locator("#gameover-summary")).to_contain_text("SOUTH brought all 4 pawns")
        button("MAIN MENU").click()
        button("1P VS AI").click()
        button("START MATCH").click()
        position([0,0,0,0],[72,75,75,75])
        dice(1,2)
        roll.click()
        expect(roll).to_be_disabled()
        dice(1,2)
        page.clock.run_for(500)
        expect(page.locator("#gameover-summary")).to_contain_text("AI · NORTH brought all 4 pawns")
        button("MAIN MENU").click()
        button("2P PASS & PLAY").click()
        button("START MATCH").click()
        for finished in range(1,5):
            dice(5,6)
            roll.click()
            enter.click()
            expect(roll).to_be_disabled()
            expect(advance).to_be_enabled()
            advance.click()
            for pair in [(6,6)]*5 + [(4,4)]:
                dice(1,2)
                roll.click()  # North cannot enter on three.
                move(*pair)
            expect(page.locator("#par-status")).to_contain_text(f"SOUTH: HOME {finished}/4")
            if finished < 4:
                dice(1,2)
                roll.click()
        expect(page.locator("#gameover-summary")).to_contain_text("SOUTH brought all 4 pawns")
        browser.close()


if __name__ == "__main__":
    main()
