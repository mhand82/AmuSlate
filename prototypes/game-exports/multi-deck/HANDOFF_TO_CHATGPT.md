# Engineering Handoff to ChatGPT — Hidden-Information Card & Tile Games (Multi-Deck Mode)

## 1. Repository & Target Architecture (`mhand82/AmuSlate`)
- **MCU & Memory:** `ESP32-WROOM-32D` (520 KiB SRAM, no external PSRAM, 4 MiB SPI Flash: `app0` 1,472 KiB, `app1` 1,472 KiB, `LittleFS` 1,024 KiB) + `ESP32-FTS02` companion board (`U3 microSD`). Future `ESP32-S3` compatibility.
- **Display & Input:** Good Display `GDEY075T7-T01` (`800×480`, 4-level grayscale `#FFFFFF`, `#CCCCCC`, `#666666`, `#111111`), `GT911` capacitive touch (`>= 44×44 px` targets), `DRV2605L` LRA haptics (effect IDs `1`, `14`, `47`, `10`, `52`, deduplicated), zero audio.

## 2. Multi-Deck Mode Architecture Contract
1. **Public vs. Private State Separation:**
   - **Public Table State:** Discard pile top, draw/tile bag remaining count, community cards or table melds/board, active turn seat, dealer/blind markers, and opponent hand/tile counts (never faces).
   - **Private Seat State:** Concealed player hand/rack stored per seat in `RTC_DATA_ATTR` + `LittleFS` (`/saves/<game_slug>.json`) and isolated per user/seat in Supabase and ESP-NOW payloads.
2. **Play Topologies:**
   - **1P vs. AI:** 3 tiers (`Beginner`, `Intermediate`, `Pro` — no Master tier). If a human quits a multiplayer seat, `Intermediate` AI takes over when `SelfReplaceWithAi` is chosen.
   - **Single-Screen Pass-and-Play:** Full-panel privacy shield (`"Pass to Player X / Tap to Reveal Hand"`) between turns plus a quick `Hide / Peek` toggle.
   - **Amuslate Network (Supabase):** Asynchronous turns via short HTTPS wake-sync-sleep bursts (`submit_move`, `quit_match`) with optimistic version locking (`SQLSTATE 40001` conflict handling).
   - **Local Network (ESP-NOW):** Peer-to-peer mesh with compact state packets (`<= 250 bytes`) and host/dealer authority.
3. **E-Ink Card & Tile Rendering Rules:**
   - Standard 52-card decks: Solid `#111111` **Clubs (♣)** and **Spades (♠)**; crisp `#111111`-stroked outline **Hearts (♥)** and **Diamonds (♦)**; ornate engraved card backs without numeric count badges.
   - Custom decks & tiles (`UNO`, `Phase 10`, `Rummikub`, `Mahjong`): Dual-coded grayscale fills/borders paired with geometric suit/color emblems (`▲`, `●`, `◆`, `★`) so every suit/color is unmistakable without color.
   - Chrome rules: Zero-scroll `800×480` frame, no hardware chip/model labels in game UIs, battery icon + percentage, and standalone `HAPTICS: ON/OFF` toggle only.

## 3. Completed v1 Builds in This Category (11 Files)
| Game | Authoritative Filename | Rules & UI Highlights |
| :--- | :--- | :--- |
| UNO | `uno_v1.html` | 108-card dual-coded deck, cross-stacking `+2`/`+4`, Draw-Until-Playable, UNO catch |
| Texas Hold'em Poker | `texas_holdem_v1.html` (`poker_v1.html`) | Heads-Up & 4-Max, side pots, 7-card evaluator, blind escalation |
| Phase 10 | `phase10_v1.html` | Dual-coded suits, Full 10 / Sprint / Quick 5, auto-detect phase & hitting |
| Blackjack | `blackjack_v1.html` | Multi-deck shoe, 3:2/6:5, Soft-17, split hands, 3-tier AI tablemates |
| Spades | `spades_v1.html` | N/W/E/S compass trick well, Nil/Blind Nil, 10-bag `-100` penalty |
| Hearts | `hearts_v1.html` | N/W/E/S compass trick well, L/R/Across/Keep pass cycle, Shoot the Moon, `J♦ -10` |
| Scrabble | `scrabble_v1.html` | 15×15 premium board, 100-tile bag, Blank (`?`) assignment, `+50` Bingo |
| Mahjong (Turn-Based) | `mahjong_v1.html` | 136 tiles, wall draws, Chow/Pong/Kong/Mahjong claims, Tenpai helper, 5-step tutorial |
| Mahjong Match | `mahjong_match_v1.html` | Turtle/Pyramid/Fortress layered layouts, Exact vs Honor Group matching |
| Rummikub | `rummikub_v1.html` | 106 tiles, 30-pt initial meld, split/extend melds, Joker swap, Reset Turn |
| Dominoes | `dominoes_v1.html` | Block, Draw, All Fives (Muggins), Double-Six & Double-Nine, serpentine train |
