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
        setup = page.locator("#setup-modal")
        close_setup = setup.get_by_role("button", name="Close", exact=True)
        expect(close_setup).to_be_focused(timeout=1000)
        close_setup.press("Shift+Tab")
        expect(setup.get_by_role("button", name="Start Sudoku")).to_be_focused()
        page.keyboard.press("Tab")
        expect(close_setup).to_be_focused()
        page.keyboard.press("Escape")
        new_setup = page.get_by_role("button", name="New / Setup", exact=False)
        expect(new_setup).to_be_focused()
        new_setup.press("Enter")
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
                first = clues.index(0)
                row, col = divmod(first, 9)
                peer = next(i for i in range(81) if i != first and not clues[i] and
                            (i//9 == row or i%9 == col or (i//27,i%9//3) == (row//3,col//3)))
                page.set_viewport_size({"width":320, "height":568})
                # set_viewport_size can resolve before the resize event reaches the game.
                page.wait_for_function("document.body.classList.contains('stack')", timeout=3000)
                board_size = page.locator("#sudoku-board").bounding_box()
                # Match the original 396px square at the stacked portrait scale.
                assert abs(board_size["width"] - 396 * 320 / 688) < 1, board_size
                assert abs(board_size["width"] - board_size["height"]) < 1, board_size
                assert page.locator(".num-btn").first.evaluate("""b => {
                    const r = b.getBoundingClientRect();
                    return b.offsetHeight >= 54 && Math.abs(r.height - b.offsetHeight * 320 / 688) < 1
                        && b.contains(document.elementFromPoint(r.x+r.width/2, r.y+r.height/2));
                }""")
                assert page.evaluate("document.documentElement.scrollWidth <= innerWidth")
                digit = solutions[0][first]
                cells.nth(peer).click()
                page.locator("#btn-notes").click()
                page.locator(".num-btn").nth(digit-1).click()
                page.locator("#btn-notes").click()
                cells.nth(first).click()
                cells.nth(first).press(str(digit))
                expect(cells.nth(first)).to_be_focused()
                cells.nth(first).press("ArrowDown" if row < 8 else "ArrowUp")
                destination = first + (9 if row < 8 else -9)
                expect(cells.nth(destination)).to_be_focused()
                expect(cells.nth(destination)).to_have_accessible_name(
                    f"Row {destination//9+1}, column {destination%9+1}, " +
                    (f"given {clues[destination]}" if clues[destination] else "empty"))
                expect(cells.nth(peer)).to_be_empty()
                undo = page.get_by_role("button", name="Undo", exact=False)
                undo.click()
                expect(cells.nth(peer)).to_have_text(str(digit), timeout=1000)
                page.get_by_role("button", name="Smart Hint", exact=False).click()
                expect(cells.nth(first)).to_have_text(str(digit))
                expect(cells.nth(peer)).to_be_empty()
                undo.click()
                expect(cells.nth(first)).to_be_empty()
                expect(cells.nth(peer)).to_have_text(str(digit))
                for i in range(81):
                    if not clues[i]:
                        cells.nth(i).click()
                        page.locator(".num-btn").nth(solutions[0][i]-1).click()
                expect(page.locator("#go-title")).to_have_text("Sudoku Solved!")
            else:
                page.get_by_role("button", name="New / Setup", exact=False).click()
        page.locator("#gameover-modal").get_by_role("button", name="Main Menu").click()
        page.get_by_role("button", name="ON (MAX 3)", exact=True).click()
        page.get_by_role("button", name="Start Sudoku").click()
        clues = [int(v or 0) for v in cells.all_text_contents()]
        page.get_by_role("button", name="New / Setup", exact=False).click()
        page.get_by_role("button", name="OFF", exact=True).click()
        page.get_by_role("button", name="10 MIN", exact=True).click()
        page.get_by_role("button", name="Cancel", exact=True).click()
        page.get_by_role("button", name="New / Setup", exact=False).click()
        expect(page.get_by_role("button", name="ON (MAX 3)", exact=True)).to_have_attribute("aria-pressed", "true")
        expect(page.get_by_role("button", name="∞", exact=True)).to_have_attribute("aria-pressed", "true")
        page.locator("#setup-modal").get_by_role("button", name="Close").click()
        page.get_by_role("button", name="New / Setup", exact=False).click()
        page.get_by_role("button", name="Hard", exact=True).click()
        page.keyboard.press("Escape")
        expect(page.get_by_role("button", name="New / Setup", exact=False)).to_be_focused()
        first = clues.index(0)
        answer = completions(clues)[0][first]
        cells.nth(first).click()
        for n, wrong in enumerate([d for d in range(1,10) if d != answer][:3], start=1):
            page.locator(".num-btn").nth(wrong-1).click()
            expect(page.locator("#hud-errors")).to_have_text(f"{n} / 3", timeout=1000)
            expect(page.locator("#hud-time")).to_contain_text(" / ∞")
        expect(page.locator("#go-title")).to_have_text("3 Errors Reached!")
        page.locator("#gameover-modal").get_by_role("button", name="Close", exact=True).click()
        undo.click()
        expect(cells.nth(first)).to_have_text(str(wrong))
        page.get_by_role("button", name="Smart Hint", exact=False).click()
        expect(cells.nth(first)).to_have_text(str(wrong))
        # Reopen the setup, start another limited round and abandon a pending change.
        new_setup.click()
        page.get_by_role("button", name="Start Sudoku").click()
        new_setup.click()
        page.get_by_role("button", name="Hard", exact=True).click()
        page.keyboard.press("Escape")
        clues = [int(v or 0) for v in cells.all_text_contents()]
        first = clues.index(0)
        answer = completions(clues)[0][first]
        cells.nth(first).click()
        for wrong in [d for d in range(1,10) if d != answer][:3]:
            cells.nth(first).press(str(wrong))
        page.get_by_role("button", name="New Board", exact=True).click()
        assert cells.all_text_contents().count("") == 34
        browser.close()


if __name__ == "__main__":
    main()
