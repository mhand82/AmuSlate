# Amuslate Card, Tile & Dice Games — Complete v1 Build Transcript & ChatGPT Integration Spec

## 1. Platform & UI Architecture (Amuslate Target Hardware & Browser Parity)
- **Display & Viewport:** Zero-scroll `800×480` landscape canvas (`Good Display GDEY075T7-T01`, 7.5-inch 4-level grayscale E-Ink: `#FFFFFF`, `#CCCCCC`, `#666666`, `#111111`), auto-scaled cleanly in browser viewports with zero scrollbars.
- **Touch & Haptics:** Minimum `44×44 px` touch targets (`GT911` capacitive touch) and audio-free tactile haptics (`DRV2605L` + `10×3 mm` coin LRA) mapped to semantic transitions:
  - `1`: Light UI tap / selection
  - `14`: Move / play / bet confirmation
  - `47`: Invalid move / illegal play
  - `10`: Turn notification
  - `52`: Game over / round resolution
- **Persistent Chrome Rules:**
  - **Top Bar:** `AMUSLATE · <GAME TITLE>`, active mode/status badge, clickable `MSG` quick-reply drawer button, standalone `HAPTICS: ON/OFF` toggle button (no extra haptic status notes), `REFRESH` full-waveform flash trigger, and clean battery icon + `94%` readout (zero hardware chip/model labels in game UIs).
  - **Left Navigation Rail:** `NEW / SETUP`, `RULES / GUIDE`, `ACTION / MOVE LOG`, `HIDE / PEEK` privacy toggle (for hidden-hand games), and `QUIT GAME` with custom E-Ink confirmation modals.
- **Multi-Deck Mode & Card/Tile Conventions:**
  - **Standard 52-Card Decks (Poker, Blackjack, Spades, Hearts):** Clubs (`♣`) and Spades (`♠`) render in solid dark `#111111` ink; Hearts (`♥`) and Diamonds (`♦`) render as crisp `#111111`-stroked white shape outlines; hidden/draw stacks use ornate engraved E-Ink card backs without numeric count badges.
  - **Hidden-Information Privacy:** Single-screen Pass & Play displays a full-panel `"PASS TO <PLAYER> / TAP TO REVEAL HAND"` privacy shield between turns plus an on-demand `HIDE / PEEK` toggle.
  - **3-Tier AI & Real-Player Names:** AI seats use `Beginner`, `Intermediate`, and `Pro` difficulty tiers (no Master tier); human players enter custom uppercase names/usernames in Pre-Game Setup.

---

## 2. Included Standalone v1 HTML Builds (15 Files)

### A. Traditional 52-Card Deck Games
1. **`texas_holdem_v1.html` — Amuslate Poker (Texas Hold'em)**
   - **Layout:** Upper/center table with seat stack pills, street badge (`PRE-FLOP` → `FLOP` → `TURN` → `RIVER` → `SHOWDOWN`), pot readout, and 5 community card slots; lower tray with 2 private hole cards, live hand-rank badge, and `FOLD`, `CHECK / CALL`, `BET / RAISE`, `ALL-IN` controls.
   - **Rules & Mechanics:** Blinds ($10/$20), 1P vs AI (4-Max) and 2P Pass & Play with privacy shield, live hand evaluation (High Card through Four of a Kind / Full House), and showdown pot awards.
2. **`blackjack_v1.html` — Amuslate Blackjack**
   - **Layout:** Upper dealer zone (hole card concealed during active round), center status banner, lower player zone with bankroll/wager readouts, and bottom wager/action bar (`-$25`, `+$25`, `DEAL`, `HIT`, `STAND`, `DOUBLE`).
   - **Rules & Mechanics:** Configurable `BLACKJACK 3:2` or `6:5` payout, `STAND SOFT 17` (`S17`) or `HIT SOFT 17` (`H17`), Ace 1/11 soft/hard calculation, natural Blackjack detection, and bankroll tracking.
3. **`spades_v1.html` — Amuslate Spades (Compass Table)**
   - **Layout:** Cross-shaped North / West / East / South trick well with directional slots (`N`, `W`, `E`, `S`), seat plaques, and bottom fanned hand tray.
   - **Rules & Mechanics:** 4-player partnership (`South & North` vs. `West & East`), follow-suit enforcement, Spades trump superiority, Nil ±100 and 250/500 point targets.
4. **`hearts_v1.html` — Amuslate Hearts (Windows Hearts Compass Table)**
   - **Layout:** Matching North / West / East / South compass table with live penalty point readouts (`PTS: S · W · N · E`) and `HEARTS: UNBROKEN` status indicator.
   - **Rules & Mechanics:** Follow-suit enforcement, Hearts breaking rule, 1 pt per Heart + 13 pts for Queen of Spades (`Q♠`), optional `J♦ -10 pts` variant, and 50/100 pt target limits.

### B. Custom-Deck Card Games
5. **`uno_v1.html` — Amuslate UNO**
   - **Layout:** Opponent card-count plaques, center engraved draw deck + discard pile + active color/direction badges + `CALL UNO!` button, and bottom private hand tray.
   - **Rules & Mechanics:** Dual-coded 4-level grayscale + geometric emblems (`▲ RED`, `● BLUE`, `◆ GREEN`, `★ YELLOW`, `✦ WILD`), `SKIP`, `REVERSE`, `+2`, `WILD`, `+4` with color chooser modal, +2 UNO callout penalty, and Pass & Play privacy shield.
6. **`phase10_v1.html` — Amuslate Phase 10**
   - **Layout:** Top seat phase/card badges, official-style diagonal-ribbon `"10"` oval medallion card back, discard pile, current Phase requirement banner, laid-melds strip, and bottom 10-card hand tray with `SORT #`, `LAY PHASE`, and `DISCARD SELECTED`.
   - **Rules & Mechanics:** Complete 10-Phase progression (Sets, Runs, Color runs), Wild (`✦`) substitution, Skip (`⊘`) restriction on discard pickup, and Pass & Play privacy shield.

### C. Tile & Word Games
7. **`scrabble_v1.html` — Amuslate Scrabble**
   - **Layout:** `15×15` premium multiplier grid (`TW` dark `#111111`, `DW / ★` light gray `#CCCCCC`, `TL` mid gray `#666666`, `DL` dashed), right-hand score/bag/action panel (`PLAY WORD`, `PASS / EXCHANGE`), and bottom 7-tile rack with `RECALL` and `SHUFFLE RACK`.
   - **Rules & Mechanics:** 100-tile English distribution including Blank (`?`) tiles, premium square word/letter multipliers, and `+50` Bingo bonus for playing all 7 tiles.
8. **`rummikub_v1.html` — Amuslate Rummikub**
   - **Layout:** Upper meld table displaying grouped Sets and Runs, lower 14-tile player rack with `SORT 123` (by number) and `SORT 777` (by color), `LAY MELD`, and `DRAW TILE`.
   - **Rules & Mechanics:** 106-tile set (`1–13` across `▲ RED`, `● BLUE`, `◆ BLACK`, `★ ORANGE` + 2 `☀ JOKER` tiles), configurable `30-PT INITIAL MELD` gate, Set/Run validation, and Pass & Play privacy shield.
9. **`dominoes_v1.html` — Amuslate Dominoes**
   - **Layout:** Central wrapping serpentine domino chain (vertical orientation for doubles, horizontal for singles), open-end pip indicators, and lower player tray (`PLAY LEFT`, `PLAY RIGHT`, `DRAW / PASS`).
   - **Rules & Mechanics:** Double-Six (28-tile) set supporting `DRAW`, `BLOCK`, and `ALL FIVES (Muggins)` scoring variants, plus Pass & Play privacy shield.
10. **`mahjong_match_v1.html` — Amuslate Mahjong Match**
    - **Layout:** Layered 3D E-Ink tile canvas (`Turtle 72`, `Pyramid 56`, `Fortress 80`) with free vs. `#CCCCCC`-blocked tile shading, `#111111` selection highlight, and `UNDO PAIR`, `HINT`, `SHUFFLE` rail actions.
    - **Rules & Mechanics:** Dual-coded Dots (`●`), Bamboo (`║`), Characters (`萬`), Winds (`東/南/西/北`), and Dragons (`中/發/白`) with open-left/right/top unblocked pair matching.
11. **`mahjong_v01.html` — Amuslate Mahjong (Turn-Based v0.1)**
    - **Layout:** Live wall counter, central discard river, `CLAIM CHOW`, `CLAIM PONG`, and `MAHJONG!` action bar, and 14-tile concealed rack with `SORT RACK`.
    - **Rules & Mechanics:** 136-tile turn-based Mahjong baseline with live wall draws, discard river claims (`Chow` / `Pong`), and 5-step beginner tutorial summary.

### D. Dice & Track Games
12. **`yahtzee_v1.html` — Amuslate Yahtzee**
    - **Layout:** Two-column zero-scroll Upper (`Aces`–`Sixes`, `/63` Subtotal, `+35` Bonus) and Lower (`3/4 of a Kind`, `Full House`, `Sm/Lg Straight`, `Yahtzee`, `Chance`, `Grand Total`) scorecard with live `[preview]` values above a 5-die hold tray.
    - **Rules & Mechanics:** 3 rolls per turn, tap-to-hold inverted `#111111` dice, automatic Upper `+35` bonus and `+100` Yahtzee bonus detection.
13. **`liars_dice_v1.html` — Amuslate Liar's Dice**
    - **Layout:** Seat dice-count badges, central current-bid display and `- QTY` / `+ QTY` / `FACE ↻` / `RAISE BID` / `CALL LIAR!` controls, and lower concealed 5-die cup with inverted `#111111` Wild `1`s.
    - **Rules & Mechanics:** Legal quantity/face raising, configurable `1s (ACES) WILD`, full-table showdown count on `CALL LIAR!`, die elimination, and Pass & Play privacy shield.
14. **`snakes_and_ladders_v1.html` — Amuslate Snakes and Ladders**
    - **Layout:** `10×10` serpentine boustrophedon board (`1`–`100`) with shaded ladder (`L▲`) and snake (`S▼`) squares alongside a right-hand standings and `ROLL DIE` panel.
    - **Rules & Mechanics:** 8 ladders, 8 snakes, configurable `EXACT 100 BOUNCE` vs. `OVERSHOOT WINS`, and 1P vs AI / 2P Pass & Play.
15. **`parcheesi_v1.html` — Amuslate Parcheesi**
    - **Layout:** 68-space cross-track grid highlighting all 12 safe rosette (`★`) spaces and suit-coded pawn tokens (`♠` South, `♦` North) alongside a twin-dice action panel (`ROLL TWIN DICE`, `ENTER PAWN (ON 5)`, `MOVE LEAD PAWN`).
    - **Rules & Mechanics:** Nest entry on `5`, safe rosette zones, capture/home bonuses, and 4-pawn race to Center Home.

---

## 3. ChatGPT Architecture & Firmware Integration Notes
- **Standalone Browser Testing:** Every `.html` file in this archive is 100% self-contained (zero external CDN scripts, fonts, or images) and runs directly in any desktop/mobile browser or embedded WebView at `800×480`.
- **ESP32-WROOM-32D / Amuslate OS Porting Hooks:**
  - **State Separation:** Each game cleanly separates public table state (board, community cards, discard top, turn index, scores) from private hands/racks (`hands`, `rack`, `dice`), matching Amuslate OS `SessionSnapshot` / `TurnSnapshot` serialization under `/saves/<game_slug>.json`.
  - **Haptic Hook:** All files expose `triggerHaptic(effectId)` mapped directly to DRV2605L ROM effect IDs (`1`, `14`, `47`, `10`, `52`), ready to bridge to native firmware `IHapticsHal::playEffect()`.
