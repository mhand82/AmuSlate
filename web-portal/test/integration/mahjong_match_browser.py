"""Independently solve all three Mahjong Match shapes, then play each solution."""
from functools import lru_cache
from itertools import combinations
from pathlib import Path
import shutil
from playwright.sync_api import expect, sync_playwright


def solve(tiles):
    # Bit masks permit a separate search using the owner layout's blocking rules.
    by_position = {(r,c,z):1<<i for i,(r,c,z,face) in enumerate(tiles)}
    gates = []
    for r,c,z,_ in tiles:
        gates.append(tuple(by_position.get(point,0) for point in ((r,c,z+1),(r,c-1,z),(r,c+1,z))))
    @lru_cache(maxsize=None)
    def visit(mask):
        if not mask:
            return ()
        free = [i for i,(upper,left,right) in enumerate(gates)
                if mask & (1<<i) and not mask & upper and not (mask & left and mask & right)]
        for a,b in combinations(free,2):
            if tiles[a][3] != tiles[b][3]:
                continue
            suffix = visit(mask ^ (1<<a) ^ (1<<b))
            if suffix is not None:
                return ((a,b),) + suffix
        return None
    return visit((1<<len(tiles))-1)


def main():
    game, = Path("web-portal/dist").rglob("mahjong_match_v1.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width":320,"height":700})
        page.add_init_script("""let seed=2709; Math.random=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296)""")
        page.goto(game.resolve().as_uri())
        def button(name):
            return page.get_by_role("button", name=name, exact=True)
        for label,count in [("TURTLE",72),("PYRAMID",56),("FORTRESS",80)]:
            button(f"{label} ({count})").click()
            button("START PUZZLE").click()
            assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
            layout = page.evaluate("tiles.map(t=>[t.r,t.c,t.z,t.face.k])")
            pairs = solve(layout)
            assert pairs is not None and len(pairs)*2 == count
            expect(page.locator("#mj-board button:disabled").first).to_be_visible()
            right = page.locator('#mj-board button:enabled').evaluate_all(
                "rows => rows.sort((a,b)=>parseInt(b.style.left)-parseInt(a.style.left))[0].dataset.tile")
            far_edge = page.locator(f'[data-tile="{right}"]')
            far_edge.click()
            expect(far_edge).to_have_attribute("aria-pressed","true")
            assert 0 <= far_edge.bounding_box()["x"] < 320
            far_edge.click()
            button("HINT").click()
            expect(page.locator(".mj-tile.hint:enabled")).to_have_count(2)
            first, second = pairs[0]
            for idx in (first,second):
                page.locator(f'[data-tile="{idx}"]').press("Enter")
            button("UNDO PAIR").click()
            expect(page.locator(".mj-tile")).to_have_count(count)
            page.evaluate("""pairs => {
                for (const [a,b] of pairs) {
                  for(const id of [a,b]) {
                    const tile=document.querySelector('[data-tile="'+id+'"]');
                    if(!tile || tile.disabled) throw Error('Expected a free tile: '+id);
                    tile.click();
                  }
                }
            }""", pairs)
            expect(page.locator("#gameover-summary")).to_contain_text("Board cleared")
            expect(page.locator(".mj-tile")).to_have_count(0)
            button("MAIN MENU").click()
        button("START PUZZLE").click()
        page.evaluate("""() => {
          tiles=[0,1,0,1].map((f,c)=>({id:c,r:0,c,z:0,face:FACES[f],removed:false}));
          Math.random=()=>0.9; render();
        }""")
        expect(page.get_by_role("status")).to_contain_text("No free pairs")
        button("SHUFFLE").click()
        expect(page.locator("#mj-remaining")).to_contain_text("FREE PAIRS: 1")
        assert page.evaluate("tiles.map(t=>t.face.k).sort()") == ["D1","D1","D2","D2"]
        browser.close()


if __name__ == "__main__":
    main()
