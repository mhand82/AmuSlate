"""Deal fixed cards, then play the final betting round through the phone UI."""
import shutil
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("texas_holdem_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 390, "height": 844}, is_mobile=True, has_touch=True)
        def button(name):
            return page.get_by_role("button", name=name, exact=True)
        page.goto(game.resolve().as_uri())
        button("2P PASS & PLAY").click()
        page.locator("#p1-name-input").fill("Table <B>")
        button("START MATCH").click()
        assert page.evaluate("innerWidth") == 390
        # In console-fit gameplay the native control scales with the entire
        # canvas; setup dialogs keep the separate 44px physical target checks.
        call = button("CALL $10")
        assert call.evaluate("""b => {
            const canvas = document.getElementById('amuslate-viewport');
            const rect = b.getBoundingClientRect();
            const scale = canvas.getBoundingClientRect().width / 800;
            return b.offsetHeight >= 36 && Math.abs(rect.height - b.offsetHeight * scale) < 1
                && b.contains(document.elementFromPoint(rect.x + rect.width/2, rect.y + rect.height/2));
        }""")
        button("CALL $10").click()
        expect(button("TAP TO REVEAL HAND")).to_be_focused()
        expect(page.locator("#hole-cards-row .back")).to_have_count(2)
        page.locator("#call-btn").evaluate("button => button.focus()")
        expect(button("TAP TO REVEAL HAND")).to_be_focused()
        button("TAP TO REVEAL HAND").click()
        button("BET / RAISE").click()
        expect(page.locator("#street-badge")).to_have_text("PRE-FLOP", timeout=1000)
        button("TAP TO REVEAL HAND").click()
        button("CALL $20").click()
        expect(page.locator("#street-badge")).to_have_text("FLOP")
        expect(page.locator("#seats-strip")).to_contain_text("TABLE <B>")
        button("TAP TO REVEAL HAND").click()
        button("ALL-IN").click()
        button("TAP TO REVEAL HAND").click()
        button("CALL $960").click()
        expect(page.locator("#gameover-title")).to_be_visible()
        assert page.evaluate("comm.length === 5 && pot === 0 && players.reduce((sum,p) => sum+p.stack,0) === 2000")

        page.goto(game.resolve().as_uri())
        button("2P PASS & PLAY").click()
        button("START MATCH").click()
        button("FOLD").click()
        expect(page.locator("#gameover-summary")).to_contain_text("PLAYER 2 won $30 uncontested")
        button("NEXT HAND").click()
        expect(page.locator("#shield-msg")).to_have_text("PASS TO PLAYER 2")
        button("TAP TO REVEAL HAND").click()
        assert page.evaluate("players.map(p => p.stack)") == [970, 1000]

        def finish(board, hands, expected_stacks, label):
            page.goto(game.resolve().as_uri())
            page.get_by_role("button", name="2P PASS & PLAY").click()
            page.get_by_role("button", name="START MATCH").click()
            page.evaluate("""([board, hands]) => {
                const cards = text => text.split(' ').map(code => {
                    const r = code.slice(0, -1);
                    return {r, s:code.slice(-1), v:RANKS.indexOf(r)+2};
                });
                comm = cards(board);
                players.forEach((p,i) => {
                    p.hand = cards(hands[i]); p.stack = 980; p.bet = 0;
                });
                pot = 40; street = 3; currentBet = 0; render();
            }""", [board, hands])
            page.get_by_role("button", name="CHECK", exact=True).click()
            page.get_by_role("button", name="TAP TO REVEAL HAND").click()
            page.get_by_role("button", name="CHECK", exact=True).click()
            expect(page.locator("#gameover-summary")).to_contain_text(label)
            assert page.evaluate("players.map(p => p.stack)") == expected_stacks

        finish("2C 3D 4H 5S 9C", ["6D 7H", "AS KD"], [1020, 980], "STRAIGHT")
        finish("2H 3H 8H KS KC", ["AH QH", "KD AD"], [1020, 980], "FLUSH")
        finish("10S JS QS KS AS", ["2D 3H", "AC AD"], [1000, 1000], "STRAIGHT FLUSH")
        finish("8C 8D 3H 3S 2C", ["AH 4S", "KH QS"], [1020, 980], "TWO PAIR")
        finish("2C 3D 4H 5S QC", ["AD KH", "QD JH"], [1020, 980], "STRAIGHT")
        # A short-stack winner can take only the main pot. The folded seat's chips stay in play.
        stacks = page.evaluate("""() => {
            const card = code => ({r:code[0], s:code[1], v:RANKS.indexOf(code[0])+2});
            comm = '2C 3D 4H 8S QC'.split(' ').map(card);
            players = ['AS 5H', 'QD JH', 'KS KD', '8C 8D'].map((hand,i) => ({
                name:'Seat '+i, startingStack:1000, stack:i === 0 ? 960 : 900,
                hand:hand.split(' ').map(card), folded:i === 3, bet:0
            }));
            pot = 340; resolveShowdown(); return players.map(p => p.stack);
        }""")
        assert stacks == [1120, 900, 1080, 900], stacks
        # Run the scheduled AI turn with a made royal flush and with a weak river hand.
        for hand, public, wager, action in [
            ("AS KS", "QS JS 10S 2H 3C", 0, "raise"),
            ("2H 3C", "7S 9D JH QC AD", 400, "fold"),
        ]:
            page.goto(game.resolve().as_uri())
            button("PRO").click()
            button("START MATCH").click()
            page.evaluate("""([hand, board, wager]) => {
                clearTimeout(aiTimer);
                let seed = 7351;
                Math.random = () => ((seed = (seed * 1664525 + 1013904223) >>> 0) / 4294967296);
                const cards = text => text.split(' ').map(code => {
                    const r = code.slice(0,-1);
                    return {r, s:code.slice(-1), v:RANKS.indexOf(r)+2};
                });
                players.length = 2;
                players[1].hand = cards(hand);
                comm = cards(board); street = 3; currentBet = wager; pot = 40 + wager;
                players.forEach((p,i) => {
                    p.bet = i ? 0 : wager; p.stack = 980 - p.bet; p.actedAt = i ? null : wager;
                });
                chooseTurn(0,false);
            }""", [hand, public, wager])
            if action == "fold":
                expect(page.locator("#gameover-summary")).to_contain_text("uncontested")
            else:
                expect(button("CALL $20")).to_be_visible()
                assert page.evaluate("players[1].bet") == 20
        browser.close()


if __name__ == "__main__":
    main()
