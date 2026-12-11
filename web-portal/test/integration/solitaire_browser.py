"""Exercise the stock, tableau, foundations and undo through Klondike's controls."""
import shutil
from pathlib import Path
from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("solitaire_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 320, "height": 700})
        page.goto(game.resolve().as_uri())
        def button(name):
            return page.get_by_role("button", name=name, exact=True)
        setup = page.get_by_role("button", name="New / Setup")
        undo = page.get_by_role("button", name="Undo Move")
        stock = button("Draw from stock")
        button("Deal Solitaire").click()
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        expect(undo).to_be_disabled()
        setup.click()
        button("Draw 3 Cards").click()
        button("Cancel").click()
        stock.press("Enter")
        assert page.evaluate("waste.length") == 1
        undo.click()
        expect(undo).to_be_disabled()
        setup.click()
        button("Draw 3 Cards").click()
        button("Deal Solitaire").click()
        deal = page.evaluate("JSON.stringify(stock)")
        for _ in range(8):
            stock.press("Enter")
        assert page.evaluate("waste.length") == 24
        button("Recycle waste").press("Enter")
        assert page.evaluate("JSON.stringify(stock)") == deal
        undo.click()
        expect(button("Recycle waste")).to_be_enabled()
        page.get_by_role("button", name="Action Log").click()
        expect(page.locator("#log-content")).not_to_contain_text("Recycled")
        page.locator("#log-modal button").first.click()

        # Select an alternating run, reject an incompatible destination, move it
        # onto a king and restore the previously covered card with Undo.
        page.evaluate("""() => {
          const c=(s,v,up=true)=>({suit:s,rank:RANKS[v-1],val:v,up});
          stock=[]; waste=[]; foundations={S:[],C:[],H:[],D:[]}; history=[]; moves=0;
          tableau=[[c('C',3,false),c('H',12),c('C',11)],[c('S',13)],[c('D',13)],[],[],[],[]];
          renderAll();
        }""")
        expect(button("Recycle waste")).to_be_disabled()
        button("Column 1: Q of hearts").press("Enter")
        button("Column 3: K of diamonds").press("Enter")
        expect(page.locator("#stat-moves")).to_have_text("0")
        button("Column 1: Q of hearts").press("Enter")
        button("Column 2: K of spades").press("Enter")
        expect(button("Column 1: 3 of clubs")).to_be_visible()
        expect(button("Column 2: J of clubs")).to_be_visible()
        undo.click()
        expect(button("Column 1: 3 of clubs")).to_have_count(0)
        expect(button("Column 1: Q of hearts")).to_be_visible()
        button("Column 2: K of spades").press("Enter")
        button("Empty column 4").press("Enter")
        expect(button("Column 4: K of spades")).to_be_visible()
        # Complete a 52-card endgame and undo both the batch and single-card sends.
        page.evaluate("""() => {
          const suitCards = s => RANKS.map((rank,i)=>({suit:s,rank,val:i+1,up:true}));
          foundations=Object.fromEntries(SUITS.map(s=>[s,suitCards(s).slice(0,12)]));
          tableau=SUITS.map(s=>[suitCards(s).at(-1)]).concat([[],[],[]]); stock=[]; waste=[];
          history=[]; selected=null; moves=0; renderAll();
        }""")
        button("Column 1: K of spades").press("Enter")
        button("hearts foundation, Q").press("Enter")
        expect(page.locator("#stat-found")).to_have_text("48 / 52")
        button("spades foundation, Q").press("Enter")
        expect(page.locator("#stat-found")).to_have_text("49 / 52")
        page.get_by_role("button", name="Auto-Send").click()
        expect(page.locator("#gameover-modal")).to_be_visible()
        expect(page.locator("#go-moves")).to_have_text("4")
        expect(page.locator("#go-draw")).to_have_text("3")
        page.locator("#gameover-modal button").first.click()
        undo.click()
        expect(page.locator("#stat-found")).to_have_text("49 / 52")
        undo.click()
        expect(page.locator("#stat-found")).to_have_text("48 / 52")
        browser.close()


if __name__ == "__main__":
    main()
