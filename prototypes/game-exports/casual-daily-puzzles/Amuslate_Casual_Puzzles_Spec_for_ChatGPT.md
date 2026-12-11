# Amuslate — Casual & Daily Puzzles Batch (v1 Specifications, Rules, UI & Functionality Transcript)

## 1. Platform & Global Amuslate UI Guardrails
All files in this batch are built as self-contained single-file HTML/CSS/JS prototypes engineered specifically for the **Amuslate** handheld tabletop gaming device:
- **Display Target:** 7.5-inch **800×480** 4-level grayscale E-Ink display (`#FFFFFF` paper white, `#CCCCCC` light-mid gray, `#666666` dark-mid gray, `#111111` solid ink black).
- **Zero-Scroll Auto-Scaling:** Every game renders inside a fixed `800×480` container (`#viewport-wrap`) that auto-scales cleanly to fit any browser window with zero scrollbars.
- **Top Status Bar (`38px` height):**
  - Left side: Game title (`AMUSLATE <GAME>`) and an active mode/difficulty pill badge.
  - Right side: Standalone **`HAPTICS: ON / OFF`** toggle button only (no extra haptic status notes or readouts), a **`REFRESH`** button that triggers a simulated E-Ink ghost-clearing screen flash, and a clean **battery icon + percentage (`94%`)**.
  - **Strict Hardware-Free UI Rule:** No hardware chip or model names (such as ESP32, GT911, DRV2605L, or Good Display part numbers) appear anywhere inside the game UI.
- **Left Navigation Rail (`118px` width):** Houses tactile `>=44px` touch buttons for `New / Setup`, in-game tools (`Hints`, `Notes`, `Direction`, `Undo`, `Action/Move Log`), and `Quit Game`.
- **Custom E-Ink Modals:** Uses crisp `3px` `#111111`-bordered modals with hard offset drop shadows (`5px 5px 0 #111111`) for Pre-Game Setup, Move/Action Logs, Quit Confirmations, and End-of-Game summaries (`Main Menu` and `New Game/Deal` actions).

---

## 2. Included Games in This Batch

### A. `wordle_v1.html` — Amuslate Wordle
- **Concept & Rules:** Guess a hidden 5-letter target word within **6 tries**.
- **Modes & Setup:**
  - **Puzzle Source:** `Today's Daily` (deterministic date-seeded selection) or `Random Word`.
  - **Difficulty Rule:** `Standard` vs. `Hard Mode` (any revealed exact-spot or misplaced letters must be reused in subsequent guesses).
- **4-Level Grayscale E-Ink Tile Encoding:**
  - **Exact Spot (`#111111` solid dark fill, `#FFFFFF` text):** Letter is in the word and in the correct position.
  - **Wrong Spot (`#CCCCCC` fill with `2.5px dashed #111111` border):** Letter is in the word but in a different slot.
  - **Not In Word (`#CCCCCC` fill, `#666666` border & text):** Letter is absent from the target word.
- **Controls & Visual Layout:**
  - Center-left 6×5 letter grid paired with a right-hand E-Ink Tile Key legend, live status banner, and streak/played counters.
  - Bottom full QWERTY touch keyboard (`>=44px` keys) whose keys dynamically mirror discovered letter states, plus a 2-use `Letter Hint` button and `Guess Log` modal.

---

### B. `sudoku_v1.html` — Amuslate Sudoku
- **Concept & Rules:** Classic 9×9 logic placement puzzle where every row, column, and 3×3 sub-box must contain the digits `1–9` without repetition.
- **Setup Options:**
  - **Difficulty Tier:** `Easy` (34 blanks), `Medium` (45 blanks), or `Hard` (53 blanks), generated dynamically via band/stack row-column shuffling and digit permutation.
  - **Time Limit:** `10 MIN`, `20 MIN`, or **`∞` (Unlimited, default)**.
  - **Error Limit:** `OFF` (default) or `ON (MAX 3)` strikes.
- **Controls & Visual Layout:**
  - Left-aligned `396×396px` 9×9 board with thick `2.5px` `#111111` 3×3 box dividers, `#CCCCCC` row/column/box peer highlighting, dashed outlines on matching digits, `#111111` inverted active cell selection, and double-underlined conflict feedback.
  - **Pencil Notes Mode (`Notes: ON/OFF`):** Renders a 3×3 candidate grid inside empty cells and automatically strips matching candidate notes from peers whenever a digit is placed.
  - **Remaining Numbers Toggle (`Remaining: OFF` by default):** Toggling ON displays remaining counts (`X left`) underneath each `1–9` keypad button.
  - Includes `Smart Hint`, `Undo`, and `ERASE CELL`.

---

### C. `crosswords_v1.html` — Amuslate Crosswords
- **Concept & Rules:** Interlocking Across and Down word puzzle built on an **open-canvas criss-cross architecture** with **zero black block squares**—only playable white letter tiles appear on the E-Ink canvas, allowing words to branch dynamically from middle intersections.
- **Setup Options:**
  - **Clue & Spelling Difficulty:** `Easy (6 Words)`, `Medium (10 Words)`, or `Hard (13 Words)`.
  - **Puzzle Selection:** `Today's Daily` (date-seeded rotation) or `Pack #1` / `Pack #2` (structured for future v2 repository-backed loading).
  - **Typing Flow:** `Skip Filled Squares` (default) vs. `Overwrite Squares`.
- **Two-State UI & Pop-Out Entry Drawer:**
  - **Full-Height Browsing View:** By default, the QWERTY keyboard is hidden so the open criss-cross board uses the full vertical height of the center workspace alongside a scrollable right-hand `Across` and `Down` clue list (which strikes through solved clues).
  - **Pop-Out Word Entry Drawer:** Tapping any letter tile or clue slides up an entry drawer over the lower board displaying the active clue (`1 Across: ...`), enlarged individual letter slots, a `DONE` button, and the QWERTY keyboard.
  - **Auto-Advance & Direction Toggle:** Typing automatically advances the cursor along the active word; tapping the active cell a second time (or pressing `Direction` / `A/D ⇄`) switches between Across and Down. Also includes `Check Word` and `Reveal Tile`.

---

### D. `solitaire_v1.html` — Amuslate Solitaire (Klondike)
- **Concept & Rules:** Classic 52-card Klondike Solitaire building four ascending suit Foundations (`A` through `K`) from seven alternating-suit Tableau columns and a Stock/Waste pile.
- **Setup Options:** `Draw 1 Card` or `Draw 3 Cards`.
- **Amuslate Card & Deck Conventions:**
  - **Dark vs. Outline Playing-Card Suits:** **Spades (`♠`) and Clubs (`♣`)** render as solid `#111111` dark symbols, while **Hearts (`♥`) and Diamonds (`♦`)** render as crisp `#111111`-stroked hollow outlines so alternating tableau builds are immediately distinguishable on 4-level grayscale E-Ink.
  - **Engraved Stock Deck:** Uses an ornate diagonal-hatched card back with stacked offset shadows and **no numeric count badge**.
- **Controls & Visual Layout:**
  - Tap a card/stack to select (`#111111` inverted highlight) and tap a destination column/foundation, or tap a selected card a second time to auto-send it to its foundation.
  - Includes bulk `Auto-Send`, `Undo Move`, and `Action Log`.

---

### E. `word_solitaire_v1.html` — Amuslate Word Solitaire
- **Concept & Rules:** Word-association solitaire built on the Amuslate Solitaire `~5:7` (`72×100px`) card layout and engraved card-back conventions.
- **Gameplay Mechanics:**
  - **Category Cards (`★ CATEGORY`):** Must first be anchored into one of the 4 empty top Foundation slots (tap card then empty slot, or tap the selected Category card twice).
  - **Asymmetrical Category Stack Totals:** Each category contains a varying number of associated words (e.g., 5, 4, 4, and 3 words), tracked live on each anchored stack as **`X / Y`**.
  - **Tableau & Penalty Rules:** Matching words can be stacked together in the 4 tableau columns to uncover buried cards, or sorted directly onto their anchored Category slot. Sorting a word onto the wrong Category costs **`-1 Move`**.

---

## 3. Prompting Tips for Continuing With ChatGPT
When sharing this archive with ChatGPT:
1. Upload the `.html` files alongside this transcript so ChatGPT can inspect the exact CSS variables (`--c0` through `--c3`), `800×480` layout structure, and modal patterns.
2. Specify any new puzzle packs, difficulty tweaks, or v2 enhancements (such as external JSON repository loading for Crosswords or expanded word-association decks for Word Solitaire) while instructing it to preserve the zero-scroll `800×480` 4-level grayscale E-Ink guardrails.
