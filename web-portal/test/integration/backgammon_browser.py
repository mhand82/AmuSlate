"""Backgammon opening hits, bar entry and near-terminal bearing off in Chromium."""
import re
import shutil
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("backgammon_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 390, "height": 844})
        page.goto(game.resolve().as_uri())
        page.locator("#bgm-2p").click()
        page.get_by_role("button", name="START MATCH").click()

        def roll(values):
            page.evaluate("v => { dice=v; renderBg(); }", values)

        def point(n):
            page.get_by_role("button", name=re.compile(f"^Point {n},")).click()

        roll([6,1])
        for n in (24,18,24,23):
            point(n)
        roll([6,1])
        for n in (12,18,1,2):
            point(n)
        expect(page.locator(".bg-bar")).to_contain_text("D:1")
        roll([2,1])
        page.locator(".bg-bar").click()
        point(23)
        expect(page.locator(".bg-bar")).to_contain_text("D:0", timeout=1000)

        # With two checkers left, an oversized die can bear off only the furthest.
        for side in ("d", "l"):
            page.evaluate("""s => {
                pts=Array(24).fill(0); bar={d:0,l:0}; off={d:0,l:0}; off[s]=13;
                const dark=s==='d'; pts[dark?0:23]=dark?1:-1; pts[dark?2:21]=dark?1:-1;
                pts[dark?23:0]=dark?-15:15;
                bgTurn=s; bgSel=null; dice=[5,5,5,5]; renderBg();
            }""", side)
            near, far = (1,3) if side == "d" else (24,22)
            point(near)
            page.locator(".bg-off").click()
            expect(page.locator(".bg-off")).to_contain_text("13/15")
            for n in (far, near):
                point(n)
                page.locator(".bg-off").click()
            expect(page.locator("#bgEndTitle")).to_contain_text("WINS!")
            page.get_by_role("button", name="VIEW BOARD").click()
            expect(page.get_by_role("button", name="ROLL DICE")).to_be_disabled()
            page.get_by_role("button", name="NEW / SETUP").click()
            page.get_by_role("button", name="START MATCH").click()
        # From the two-point, bearing off directly would forfeit a usable die.
        legal = page.evaluate("""() => {
            bgTurn='d'; pts=Array(24).fill(0); pts[1]=1; pts[23]=-15;
            off={d:14,l:0}; bar={d:0,l:0}; dice=[2,1]; return legalBgMoves();
        }""")
        assert legal == [{"from":1,"to":0,"die":1}]
        # If just one die can be used, the higher value is mandatory.
        assert page.evaluate("""() => {
            pts[1]=0; pts[0]=1; dice=[1,6]; return legalBgMoves();
        }""") == [{"from":0,"to":"off","die":6}]
        # Both advanced tiers hit a blot when the other available move leaves it alone.
        assert page.evaluate("""() => {
            bgTurn='l'; pts=Array(24).fill(0); pts[0]=-2; pts[4]=-2; pts[5]=1;
            bar={d:0,l:0}; dice=[1]; const legal=legalBgMoves();
            return ['Intermediate','Pro'].map(tier=>{bgAi=tier;return chooseBgAiMove(legal).to;});
        }""") == [5,5]
        browser.close()


if __name__ == "__main__":
    main()
