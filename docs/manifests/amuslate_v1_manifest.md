# Amuslate v1 Games & OS v1.0 Export Manifest

## 1. Platform & OS v1.0 Specification
- **Display & UI:** Good Display `GDEY075T7-T01` (`800x480`, 4-level grayscale: `#FFFFFF`, `#CCCCCC`, `#666666`, `#111111`), zero-scroll layout, minimum `44x44 px` touch targets (`GT911`), no hardware chip/model labels in game UIs.
- **Haptics & Audio:** `DRV2605L` + `10x3 mm` coin LRA (`Light Tap = 1`, `Move Confirm = 14`, `Invalid Move = 47`, `Turn Notification = 10`, `Game Over = 52`); audio-free (`no speaker or buzzer`).
- **Compute, Memory & Storage:** `ESP32-WROOM-32D` (520 KiB SRAM, no PSRAM, 4 MiB flash - `app0` 1,472 KiB, `app1` 1,472 KiB, `LittleFS` 1,024 KiB, `coredump` 64 KiB, `nvs` 20 KiB, `otadata` 8 KiB), `RTC slow memory` fast-resume, and `U3 microSD` modular packs under `/amuslate/...`.
- **Top Chrome & Navigation:** Persistent top bar (`AMUSLATE` title, status/player badge, clickable Messages/Invites/Your Turn alerts, standalone `HAPTICS: ON/OFF` toggle, `REFRESH` full-waveform button, battery icon + percentage), Front-Menu Wi-Fi (`SCAN`, keypad password entry, `ADD HIDDEN`), and left rail (`ALL GAMES`, `ACTIVE`, `MODE FILTER`, `ACCOUNT`, `SYSTEM`).
- **Multi-Deck & AI Conventions:** 3-tier AI (`Beginner`, `Intermediate`, `Pro`; `Intermediate` AI subs in when a player quits), single-screen Pass-and-Play privacy shields + `Hide / Peek` toggle, solid dark `Clubs & Spades` vs. outline `Hearts & Diamonds`, and engraved card backs without count badges.

## 2. Recorded v1 / v.01 Game Baselines (28 Total)

| Game | Version | Category | Primary File(s) | Key Baseline Notes |
| :--- | :--- | :--- | :--- | :--- |
| **Backgammon** | `v1` | Grid & Strategy | `backgammon_v1.html` | Pop-out digital dice roller, 3-tier AI |
| **Battleship** | `v.01` | Deduction & Tabletop | `battleship_v01.html` | 5-ship fleet placement & A1-J10 combat baseline |
| **Blackjack** | `v1` | Card & Tile | `blackjack_v1.html` | Multi-Deck 52-card conventions |
| **Checkers** | `v.1` | Grid & Strategy | `checkers_v1.html`, `checkers_game.html` | 1-32 board notation, mandatory jumps, undo/quit modals |
| **Chess** | `v.1` | Grid & Strategy | `chess_game.html` | Alpha-beta AI, move log, undo confirmation |
| **Connect Four** | `V.1` | Grid & Strategy | `connect_four_v1.html` | 4, 5, or 6-in-a-row win conditions |
| **Crosswords** | `v1` | Casual & Puzzles | `crosswords_v1.html` | Open-canvas multi-tier layouts, pop-out word entry drawer |
| **Dominoes** | `v1` | Card & Tile | `dominoes_v1.html` | Block, Draw, All Fives (Muggins), Double-Six & Double-Nine |
| **Dots and Boxes** | `v1` | Grid & Strategy | `dots_and_boxes_v1.html` | 4x4, 5x5, 6x6 grids, 3-tier AI |
| **Go** | `v.01` | Grid & Strategy | `go_v01.html` | 9x9 / 13x13 / 19x19 boards + beginner *How to Play* tutorial |
| **Gomoku** | `v1` | Grid & Strategy | `gomoku_v1.html` | 13x13, 15x15, 19x19 boards, Standard 5+ & Exact 5 |
| **Hearts** | `v1` | Card & Tile | `hearts_v1.html` | Compass table, L/R/Across/Keep pass cycle, Shoot the Moon, optional `J-Diamonds -10` |
| **Liar's Dice** | `v1` | Track, Dice & Story | `liars_dice_v1.html` | Pop-out cup shake, Pass-and-Play privacy shield, 1s Wild & Spot On |
| **Mahjong Match** | `v1` | Card & Tile | `mahjong_match_v1.html` | Turtle, Pyramid, and Fortress layouts, dual-coded tiles |
| **Othello / Reversi** | `V.1` | Grid & Strategy | `othello_v1.html` | 8x8 board, automatic pass logging, flip board |
| **Phase 10** | `v1` | Card & Tile | `phase10_v1.html` | Dual-coded grayscale suits, Full 10 / Sprint / Quick 5 variants |
| **Poker (Texas Hold'em)** | `v1` | Card & Tile | `texas_holdem_v1.html`, `poker_v1.html` | Multi-Deck privacy shields & 3-tier AI |
| **Rummikub** | `v1` | Card & Tile | `rummikub_v1.html` | 106-tile set, 30-pt initial meld gate, table split/extend & Joker swap |
| **Scrabble** | `v1` | Card & Tile | `scrabble_v1.html` | 15x15 premium board, 100-tile bag, Blank (`?`) assignment, +50 Bingo |
| **Snakes and Ladders** | `v1` | Track, Dice & Story | `snakes_and_ladders_v1.html` | 1d6 race track with ladders and chutes |
| **Solitaire** | `v1` | Casual & Puzzles | `solitaire_v1.html` | Draw 1 / Draw 3 Klondike, solid dark Clubs/Spades vs. outline Hearts/Diamonds |
| **Spades** | `v1` | Card & Tile | `spades_v1.html` | 4-player partnership, Nil/Blind Nil, 10-bag `-100` sandbagging penalty |
| **Sudoku** | `v1` | Casual & Puzzles | `sudoku_v1.html` | Easy/Medium/Hard, Remaining toggle (default OFF), 10m/20m/unlimited timer |
| **Tic-Tac-Toe** | `v1` | Grid & Strategy | `tictactoe_v1.html` | 3x3, 4x4, Misere 3x3, no AI difficulty selector; System Tutorial game |
| **UNO** | `v1` | Card & Tile | `uno_v1.html` | Dual-coded geometric color emblems, optional Draw Stacking |
| **Word Solitaire** | `v1` | Casual & Puzzles | `word_solitaire_v1.html` | 5:7 card proportions, X/Y stack totals (scheduled for future refinement) |
| **Wordle** | `v1` | Casual & Puzzles | `wordle_v1.html` | Daily & random 5-letter puzzles, 6 tries, Hard Mode |
| **Yahtzee** | `v1` | Track, Dice & Story | `yahtzee_v1.html` | Pop-out 5-dice roller, +35 upper bonus, +100 Yahtzee bonus & Joker rules |
