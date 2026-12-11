"""Solve independently from the visible clues, then play through the browser controls."""
import shutil
from pathlib import Path

from playwright.sync_api import expect, sync_playwright


def completions(clues):
    cells = clues.copy()
    results = []
    def search():
        choice = None
        options = None
        for i, value in enumerate(cells):
            if value:
                continue
            row, col = divmod(i, 9)
            used = set(cells[row*9:row*9+9]) | set(cells[col::9])
            box = (row//3)*27 + (col//3)*3
            for start in (box, box+9, box+18):
                used.update(cells[start:start+3])
            digits = set(range(1,10)) - used
            if not digits:
                return
            if options is None or len(digits) < len(options):
                choice, options = i, digits
        if choice is None:
            results.append(cells.copy())
            return
        for digit in options:
            cells[choice] = digit
            search()
            cells[choice] = 0
            if len(results) == 2:
                break
    search()
    return results


def main():
    game, = Path("web-portal/dist").rglob("sudoku.html")
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width":800,"height":480})
        page.add_init_script("""let seed=3927;
            Math.random=()=>((seed=(Math.imul(seed,1664525)+1013904223)>>>0)/4294967296);""")
        page.goto(game.resolve().as_uri())
        masks, base = page.evaluate("[hardClues, BASE_SOLUTION.flat()]")
        for mask in masks:
            clues = [value if flag == "1" else 0 for value, flag in zip(base,mask)]
            assert clues.count(0) == 53 and completions(clues) == [base]
        for tier, blanks in (("Hard",53), ("Medium",45), ("Easy",34)):
            page.get_by_role("button", name=tier, exact=True).click()
            page.get_by_role("button", name="Start Sudoku").click()
            cells = page.locator(".s-cell")
            clues = [int(v or 0) for v in cells.all_text_contents()]
            assert clues.count(0) == blanks
            solutions = completions(clues)
            assert len(solutions) == 1, f"{tier} clues admit {len(solutions)} solutions"
            if tier == "Easy":
                for i in range(81):
                    if not clues[i]:
                        cells.nth(i).click()
                        page.locator(".num-btn").nth(solutions[0][i]-1).click()
                expect(page.locator("#go-title")).to_have_text("Sudoku Solved!")
            else:
                page.get_by_role("button", name="New / Setup", exact=False).click()
        browser.close()


if __name__ == "__main__":
    main()
