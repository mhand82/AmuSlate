"""Play Hearts and Spades rounds with opening, follow-suit, scoring and bid fixtures."""
from pathlib import Path
import shutil
from playwright.sync_api import expect, sync_playwright


def main():
    root = Path("web-portal/dist")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width":320,"height":700})
        page.clock.install(time="2026-01-01T10:00:00Z")
        page.clock.pause_at("2026-01-01T10:01:00Z")
        def button(name):
            return page.get_by_role("button", name=name, exact=True)
        def game(name):
            page.goto(next(root.rglob(name + "_v1.html")).resolve().as_uri())
        def suit_deal(suits, totals, opener, auctions=None):
            page.evaluate("""([suits,totals,opener,auctions]) => {
                clearTimeout(settleTimer);
                hands=suits.map(s=>RANKS.map((r,i)=>({s,r,v:i+2})));
                trick=[]; scores=totals; turn=opener; broken=false; finished=false; peekHide=false;
                tricksWon=[0,0,0,0]; penalties=[0,0,0,0]; jackSeat=-1;
                bidding=auctions!==null;
                if (bidding) bids=auctions;
                advance();
            }""", [suits, totals, opener, auctions])
        def play_hand(suit):
            for rank in ["2","3","4","5","6","7","8","9","10","J","Q","K","A"]:
                b = button(rank + " of " + suit)
                expect(b).to_be_enabled()
                b.press("Enter")
                assert page.locator("#south-hand button:enabled").count() == 0
                page.clock.run_for(650)
                if rank != "A":
                    expect(page.locator("#south-hand button:enabled").first).to_be_focused()

        game("hearts")
        button("J♦ -10 PTS").click()
        button("START MATCH").click()
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        suit_deal(["C","D","H","S"], [0,24,24,24], 0)
        expect(button("2 of clubs")).to_be_enabled()
        expect(button("A of clubs")).to_be_disabled()
        play_hand("clubs")
        expect(page.locator("#gameover-summary")).to_have_text("SOUTH wins · -10 / 50 / 50 / 50")
        button("MAIN MENU").click()
        button("START MATCH").click()
        # West holds the opening club. South has no club and must avoid
        # a first-trick penalty while an ordinary diamond is available.
        page.evaluate("""() => {
            const card=(s,v)=>({s,v,r:RANKS[v-2]});
            hands=[[card('S',12),card('D',4),card('H',4)],[card('C',2),card('D',2),card('D',3)],
              [card('C',7),card('S',5),card('H',3)],[card('C',3),card('S',3),card('H',2)]];
            trick=[]; tricksWon=[0,0,0,0]; turn=1; advance();
        }""")
        expect(button("Q of spades")).to_be_disabled()
        expect(button("4 of hearts")).to_be_disabled()
        button("4 of diamonds").click()
        page.clock.run_for(650)
        # North won with the seven of clubs, so North's card leads the next trick.
        assert page.evaluate("trick[0].seat") == 2
        expect(button("Q of spades")).to_be_enabled()
        expect(button("4 of hearts")).to_be_disabled()

        game("spades")
        button("START MATCH").click()
        suit_deal(["C","D","H","S"], [190,40], 0, [1,4,3,4])
        page.evaluate("bags=[0,7]")
        expect(button("2 of clubs")).to_be_disabled()
        page.get_by_label("Your bid").select_option("0")
        button("Confirm bid").click()
        play_hand("clubs")
        expect(page.locator("#gameover-summary")).to_have_text("SOUTH & NORTH wins · 260 / 25")
        assert page.evaluate("bags") == [0,2]
        button("MAIN MENU").click()
        button("START MATCH").click()
        suit_deal(["S","C","H","D"], [50,300], 0, [0,2,4,3])
        page.get_by_label("Your bid").select_option("0")
        button("Confirm bid").click()
        play_hand("spades")  # Only trump in hand; a spade lead is legal even before broken.
        expect(page.locator("#gameover-summary")).to_have_text("WEST & EAST wins · -1 / 250")
        button("MAIN MENU").click()
        button("NIL ±100").click()
        button("START MATCH").click()
        expect(page.locator('#south-bid option[value="0"]')).to_have_count(0)
        browser.close()


if __name__ == "__main__":
    main()
