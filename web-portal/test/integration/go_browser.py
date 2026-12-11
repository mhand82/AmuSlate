"""Go capture, simple ko, suicide, pass and end-of-game controls."""
from pathlib import Path
import shutil

from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("go_v01.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 390, "height": 844})
        page.goto(game.resolve().as_uri())
        def press(name):
            page.get_by_role("button", name=name, exact=True).click()

        page.locator("#gm-2p").click()
        press("START MATCH")
        def play(r, c):
            page.locator(".go-pt").nth(9*r+c).click()

        for r,c in [(1,0),(0,0),(8,8),(0,2),(8,7),(1,1),(0,1)]:
            play(r,c)
        expect(page.locator("#goCap")).to_have_text("B: 1 | W: 0")
        play(0,0)
        expect(page.locator("#goCap")).to_have_text("B: 1 | W: 0", timeout=1000)
        expect(page.locator("#goTurn")).to_have_text("WHITE TO MOVE")
        play(6,6)
        play(7,7)
        play(0,0)
        expect(page.locator("#goCap")).to_have_text("B: 1 | W: 1")
        # A different corner with two black neighbors is suicide for White.
        play(7,8)
        play(8,0)
        play(7,0)
        play(3,3)
        play(8,1)
        expect(page.locator("#goCap")).to_have_text("B: 2 | W: 1")
        play(8,0)
        expect(page.locator("#goTurn")).to_have_text("WHITE TO MOVE")
        page.locator("#pass-turn").click()
        page.locator("#pass-turn").click()
        expect(page.locator("#gEndTitle")).to_contain_text("WINS!")
        press("VIEW BOARD")
        expect(page.locator("#goPts button:enabled")).to_have_count(0)
        expect(page.locator("#pass-turn")).to_be_disabled()
        press("NEW / SETUP")
        page.locator("#gm-ai").click()
        press("START MATCH")
        page.get_by_role("button", name="Row 1, column 1, empty", exact=True).press("Enter")
        expect(page.locator("#pass-turn")).to_be_disabled()
        expect(page.locator(".go-stone")).to_have_count(2)
        expect(page.locator("#pass-turn")).to_be_enabled()
        press("NEW / SETUP")
        press("HOW TO PLAY")
        expect(page.locator("#gs19")).to_be_disabled()
        press("START MATCH")
        expect(page.locator("#pass-turn")).to_be_disabled()
        for r,c in [(3,3),(4,3),(3,5),(5,2)]:
            play(r,c)
        expect(page.locator("#goCap")).to_have_text("B: 1 | W: 0")
        expect(page.locator("#goCoach")).to_contain_text("Tutorial complete")
        expect(page.locator("#pass-turn")).to_be_enabled()
        browser.close()


if __name__ == "__main__":
    main()
