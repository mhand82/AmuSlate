# Batch 2 · Game display and navigation register

[Original GitHub audit](https://github.com/mhand82/AmuSlate/actions/runs/49182672651) · 29 games · 145 viewport cases · 290 PNGs. The supplied ZIP matches the upload SHA-256 b0439c1a6a910b9e0821fdc681c64dcd2eb62dae2dd5468cc7f4a42c429ee5f2.

Each ID matches the PNG prefix. For example, 07-phase10_v1-320x700-play.png pairs with the corresponding initial image. The JSON game path and viewport identify each measurement. Viewports were 1280×800, 768×1024, 390×844, 844×390 and 320×700. Measurements below are from desktop unless indicated. Scroll and client sizes are logical CSS pixels. Bounding boxes include scaling.

## Shared findings and disposition

* **P1 · Exit path, all 29** — The labels alone could not establish navigation. All three source families confirmed quit to setup. Generated confirmations now return to player.html#library by relative URL. Keep Playing and New Setup remain separate.
* **P1 · Mobile readability, all 29** — The 23 games that reached play used 320×192 on the narrowest phone, shrinking a 44 px button to 17.6 px. Stack controls below play in portrait, use an independent status area for strategy games and offer Enlarge / Fit game on compact screens. The full overview still has small text. Detail mode allows scrolling.
* **P1 · Bounds, IDs 19–23 and 25–27** — The strategy shell had 480 px of content inside 474 px. Size the main area to the remaining space after the header and borders. Preserve square boards, rectangular boards and native coordinate systems as appropriate.
* **P1 · Audit coverage, IDs 04, 15–18 and 28** — 30 nominal play images still showed setup. The original expression only matched Start Match and Start Game. No gameplay pass or clipping diagnosis was inferred from hidden elements. Exercise all start/deal labels and wait for the refresh flash to end.
* **P2** indicates additional readability or resilience work. The shared P1 findings still apply. Long-hand risks are inferred from layout rules, not observed full matches.

## Per-game evidence and repairs

| ID | Priority | Export | Game | Finding | Batch 2 action |
|---|---|---|---|---|---|
| 00 | P2 | blackjack_v1.html | Blackjack | Wager, deal and hit controls shrink with the empty table. | Keep action row clear and move utilities below in portrait. |
| 01 | P2 | dominoes_v1.html | Dominoes | Opening tiles are legible on desktop but fit into a tiny rack on phones. | Scroll longer hands horizontally and reserve rack space. |
| 02 | P1 | hearts_v1.html | Hearts | Phone compass layout crowds the active trick and makes the hand difficult to read. | Restore three columns and fit played cards to slots. |
| 03 | P2 | liars_dice_v1.html | Liar’s Dice | Bid adjustments and call action are dense in the center. | Scale the complete bidding area together and allow enlargement. |
| 04 | P1 | mahjong_match_v1.html | Mahjong Match | Setup persisted. Hidden mobile tile overflow is inconclusive. | Use Start Puzzle and check the tile field after dismissal. |
| 05 | P1 | mahjong_v01.html | Mahjong | 98 px tray has 82 px inside for a 36 px action and 52 px tile row. | Separate discard and rack with extra height and horizontal scrolling. |
| 06 | P1 | parcheesi_v1.html | Parcheesi | 12-column track has flattened 24 px high spaces. | Square the spaces and enlarge labels without changing the route. |
| 07 | P1 | phase10_v1.html | Phase 10 | Numbered cards show undefined. Hand touches action buttons. | Read the color emblem from the correct property and reserve selection clearance. |
| 08 | P1 | rummikub_v1.html | Rummikub | Rack can wrap under its fixed lower boundary when drawing. | Scroll the rack and meld area independently. |
| 09 | P2 | scrabble_v1.html | Scrabble | 497 × 497 board is square. Premium labels and rack shrink in portrait. | Preserve the grid and enlarge on demand. |
| 10 | P1 | snakes_and_ladders_v1.html | Snakes and Ladders | 597 × 572 board compresses ten rows. | Use a 420 × 420 logical board and larger cell numbers. |
| 11 | P1 | spades_v1.html | Spades | Bid selector competes with the trick area on phones. | Keep opponents beside the trick and reserve the bidding row. |
| 12 | P2 | texas_holdem_v1.html | Texas Hold’em | Raise controls and hole cards share a dense lower strip. | Keep action groups together and provide detail view. |
| 13 | P1 | uno_v1.html | UNO | Hand scroll height 79 exceeds 76 px client. Extra cards can disappear. | Increase tray height and enable horizontal scrolling. |
| 14 | P2 | yahtzee_v1.html | Yahtzee | Score categories shrink to fine print on narrow screens. | Expand the portrait scorecard and keep the columns aligned. |
| 15 | P1 | crosswords_v1.html | Crosswords | Setup persisted. Workspace 442 vs 436 px and board bounds include uneven row and column counts. | Fit center to workspace and verify Start Crossword. Keep square tiles. |
| 16 | P1 | solitaire_v1.html | Solitaire | Setup persisted. Hidden tableau at 320 px is inconclusive. | Verify Deal Solitaire and retain seven columns. |
| 17 | P1 | word_solitaire_v1.html | Word Solitaire | Setup persisted. Hidden stock and category row overflow on phones. | Verify Deal Puzzle with stock and slots visible. |
| 18 | P1 | wordle_v1.html | Wordle | Setup persisted. Hidden keyboard overflow on phones. | Verify Start Wordle and show all keyboard rows. |
| 19 | P1 | backgammon_v1.html | Backgammon | Six-pixel shell overflow. Rectangular points board is intentional. | Fit main area and keep bar and off columns. |
| 20 | P1 | checkers_v1.html | Checkers | Six-pixel shell overflow despite square 527 px board. | Fit main area and keep all eight ranks. |
| 21 | P1 | chess_game.html | Chess | Six-pixel shell overflow below square 535 px board region. | Fit main area and preserve captured pieces panel. |
| 22 | P1 | connect_four_v1.html | Connect Four | Six-pixel shell overflow. 608 × 521 matches seven by six. | Keep circular cells and clear the bottom row. |
| 23 | P1 | dots_and_boxes_v1.html | Dots and Boxes | Six-pixel shell overflow around square 497 px grid. | Preserve outer dots and fit the status rail. |
| 24 | P1 | go_v01.html | Go | 800 × 480 desktop shell capped at 1×. Board is already square. | Use common fit and keep line and input layers aligned. |
| 25 | P1 | gomoku_v1.html | Gomoku | Six-pixel shell overflow and fine intersections on mobile. | Keep line and point layers together with a larger portrait grid. |
| 26 | P1 | othello_v1.html | Othello | Six-pixel shell overflow next to square grid. | Fit status panel and preserve circular pieces. |
| 27 | P1 | tictactoe_v1.html | Tic-tac-toe | Six-pixel shell overflow even on a sparse board. | Fit HUD and preserve square cells. |
| 28 | P1 | sudoku.html | Sudoku | Setup persisted. Hidden play area overflow is inconclusive. | Verify Start Sudoku with the board and keypad visible. |

## Validation

Six viewport changes per game passed locally (174 checks) for logical dimensions, uniform scaling, centering and visible bounds. Portrait controls for dealing with dominoes, raising bids, rolling in both race games, betting and choosing score categories were enlarged. Local Playwright with headless Edge on generated beta game pages reached play, canceled quit, reopened quit and navigated to the library in 145/145 cases. All 116 compact cases enlarged and returned to fit. No page errors, undefined/NaN labels or hidden overflow above 2 logical pixels were recorded in sampled gameplay. Enabled button and select centers were hit-tested except for intentionally layered Mahjong Match tiles. This covers setup and opening play, not every deal, late-game state, device or browser. The exports remain unchanged. No production release or account changes are part of this batch.
