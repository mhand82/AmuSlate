"""Exercise category stacking, penalties, undo, and both complete 20-card deals."""
from pathlib import Path
import shutil
from playwright.sync_api import expect, sync_playwright


def main():
    game, = Path("web-portal/dist").rglob("word_solitaire_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width":320,"height":700})
        page.goto(game.resolve().as_uri())
        def button(label):
            return page.get_by_role("button", name=label, exact=True)
        def press(label):
            button(label).press("Enter")
        undo = page.get_by_role("button", name="Undo Move")
        button("Deal Puzzle").click()
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
        page.evaluate("""() => {
            const card=(text,cat,up)=>({type:'word',text,cat,up});
            tableau=[[card('IRON','METALS',false),card('MARS','PLANETS',true),card('VENUS','PLANETS',true)],[],[],[]];
            slots=[{cat:'METALS',count:0,topWord:'METALS'},null,null,null];
            stock=[]; waste=[]; movesLeft=1; renderAll();
        }""")
        press("Column 1, word MARS")
        press("Column 1, word VENUS")
        expect(button("Column 1, word IRON")).to_have_count(0)
        expect(page.locator("#stat-moves")).to_have_text("1")
        press("METALS category stack")
        expect(page.locator("#go-title")).to_have_text("No Moves Left")
        page.locator("#gameover-modal").get_by_role("button", name="Close").click()
        expect(button("Column 1, word VENUS")).to_be_disabled()
        expect(button("Recycle waste")).to_be_disabled()
        undo.click()
        expect(page.locator("#stat-moves")).to_have_text("1")
        expect(undo).to_be_disabled()
        press("Column 1, word MARS")
        press("Empty column 2")
        expect(page.locator("#go-title")).to_have_text("No Moves Left")
        page.locator("#gameover-modal").get_by_role("button", name="Close").click()
        expect(button("Column 1, word IRON")).to_be_visible()
        undo.click()
        expect(button("Column 1, word IRON")).to_have_count(0)
        page.get_by_role("button", name="New / Setup").click()

        for pack in range(2):
            page.locator(f'[data-grp="pack"][data-val="{pack}"]').click()
            button("Deal Puzzle").click()
            # Rearrange the actual twenty pack cards into a legal opening deal:
            # four category tops, six covered words and ten stock words.
            categories = page.evaluate("""() => {
                const deck=stock.concat(...tableau);
                const cats=deck.filter(c=>c.type==='cat');
                const words=deck.filter(c=>c.type==='word');
                tableau=cats.map((c,i)=>words.splice(0,i).map(w=>({...w,up:false})).concat({...c,up:true}));
                stock=words.map(w=>({...w,up:false})); renderAll();
                return cats.map(c=>c.cat);
            }""")
            assert len(set(categories)) == 4
            for i, cat in enumerate(categories, 1):
                press(f"Column {i}, category {cat}")
                press(f"Empty category slot {i}")
            for col in range(1,5):
                for _ in range(col-1):
                    tile = page.locator(f".ws-col:nth-child({col}) button.w-card")
                    label = tile.get_attribute("aria-label")
                    press(label)
                    press(label)
            for _ in range(10):
                press("Draw a card")
                label = page.locator("#ws-waste button").get_attribute("aria-label")
                press(label)
                press(label)
            expect(page.locator("#go-title")).to_have_text("All Words Sorted!")
            expect(page.locator("#go-sorted")).to_have_text("16/16")
            expect(page.locator("#go-moves")).to_have_text("2")
            button("Main Menu").click()
        browser.close()


if __name__ == "__main__":
    main()
