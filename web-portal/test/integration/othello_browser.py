"""Verify complete Othello rounds against an independent flip-and-pass oracle."""
import random
import shutil
from pathlib import Path
from playwright.sync_api import expect, sync_playwright


def next_boards(board, side):
    result = {}
    for square, value in enumerate(board):
        if value != ".":
            continue
        changed = []
        for dr, dc in ((0,1),(0,-1),(1,0),(-1,0),(1,1),(-1,-1),(1,-1),(-1,1)):
            row, col = divmod(square, 8)
            line = []
            while True:
                row += dr
                col += dc
                if not (0 <= row < 8 and 0 <= col < 8) or board[row*8+col] == ".":
                    break
                if board[row*8+col] == side:
                    changed.extend(line)
                    break
                line.append(row*8+col)
        if changed:
            after = list(board)
            for slot in changed + [square]:
                after[slot] = side
            result[square] = "".join(after)
    return result


def main():
    game, = Path("web-portal/dist").rglob("othello_v1.html")
    initial = "."*27 + "wb" + "."*6 + "bw" + "."*27
    with sync_playwright() as pw:
        browser = pw.chromium.launch(executable_path=shutil.which("google-chrome"))
        page = browser.new_page(viewport={"width": 390, "height": 844})
        page.goto(game.resolve().as_uri())
        def button(name):
            return page.get_by_role("button", name=name, exact=True)

        for seed, title, counts in ((2,"WHITE WINS!",(26,38)), (3,"BLACK WINS!",(44,20)), (40,"DRAW GAME!",(32,32))):
            button("TWO-PLAYER").click()
            button("START MATCH").click()
            board, side = initial, "b"
            rng = random.Random(seed)
            steps = []
            passes = 0
            while True:
                legal = next_boards(board, side)
                if not legal:
                    side = "w" if side == "b" else "b"
                    legal = next_boards(board, side)
                    if not legal:
                        break
                    passes += 1
                pos = rng.choice(list(legal))
                board = legal[pos]
                steps.append([pos, board])
                side = "w" if side == "b" else "b"
            # Every move goes through the rendered control. Check all 64 squares after each one.
            page.evaluate("""steps => {
                const cells=()=>Array.from(document.querySelectorAll('#othBoard button'));
                for (const [index,expected] of steps) {
                  const target=cells()[index];
                  if (target.getAttribute('aria-disabled')!=='false') throw Error('Legal move disabled');
                  target.click();
                  const actual=cells().map(b=>b.querySelector('.odisc')?.classList.contains('w')?'w':
                      b.querySelector('.odisc')?'b':'.').join('');
                  if (actual!==expected) throw Error('Disc mismatch at square '+index);
                }
            }""", steps)
            assert passes and (board.count("b"),board.count("w")) == counts
            expect(page.locator("#oEndTitle")).to_have_text(title)
            expect(page.locator("#othTurn")).to_have_text("MATCH OVER")
            expect(page.locator('#othBoard [aria-disabled="false"]')).to_have_count(0)
            button("NEW GAME").click()

        button("1P VS AI").click()
        button("MASTER").click()
        button("START MATCH").click()
        # A reachable position after 58 placements. H8 loses 30–34, H7 wins 37–27.
        position = "bbwwwwwwbbbwwbwbbwwbwwbbbbwbwbbbbwwwbwbbbbwwbwbbbbbwwwb.wwwwwwb."
        choices = next_boards(position, "w")
        assert set(choices) == {55,63}
        for index, margin in ((55,10),(63,-4)):
            after = choices[index]
            replies = next_boards(after, "b") or next_boards(after, "w")
            assert len(replies) == 1
            terminal, = replies.values()
            assert terminal.count("w")-terminal.count("b") == margin
        page.evaluate("""s => {
            ob=s.match(/.{8}/g).map(row=>[...row].map(c=>c==='.'?'':c));
            oturn='w'; renderOth(); playWhite();
        }""", position)
        expect(button("H7, white")).to_be_visible()
        button("H8, empty").press("Enter")
        expect(page.locator("#oEndTitle")).to_have_text("WHITE WINS!")
        expect(page.locator("#oEndDesc")).to_contain_text("Black: 27, White: 37")
        browser.close()


if __name__ == "__main__":
    main()
