# Amuslate

Amuslate is a portable, refrigerator-mountable 7.5-inch E-ink tabletop gaming tablet built on the ESP32 platform. Designed for ultra-low power consumption, silent tactile feedback, and seamless solo, local peer-to-peer, and cloud multiplayer sessions.

## Core Features
* **7.5" Capacitive E-Ink Display:** 800×480 resolution with hybrid 4-level grayscale and fast 1-bit partial screen refreshes.
* **Silent Tactile Haptics:** LRA haptic feedback via DRV2605L for touch and move confirmation—no audio buzzers or speakers.
* **Magnetic Mounting:** Side-mounted neodymium cylinder magnets inside a 3D-printed PETG-CF enclosure with an optional sliding tambour screen cover.
* **Multi-Mode Connectivity:** Offline AI opponents, local peer-to-peer play via ESP-NOW, and asynchronous cloud multiplayer backed by Supabase.
* **Persistent State:** Automatic game state saving to LittleFS and RTC memory across deep-sleep cycles.

## Game Library & Development Roadmap

### Active Baselines & Prototypes
| Game | Current Baseline | Status |
| :--- | :--- | :--- |
| **Chess** | `chess v.1` | Playable baseline (4-tier AI, move log, undo prompt, ESP-NOW & Supabase) |
| **Checkers** | `checkers v.1` | Playable baseline |
| **Othello** | `Othello V.1` | Playable baseline |
| **Connect Four** | `Connect Four V.1` | Playable baseline (4/5/6-in-a-row modes, winner modal) |
| **Battleship** | `battleship v.01` | Early prototype |
| **Go** | `go v.01` | Early prototype (includes interactive beginner tutorial) |
| **Prohibition Bootlegger** | Spec / Concept | Oregon Trail-inspired survival & ambush game (`docs/game-design/prohibition-bootlegger.md`) |

### Planned Backlog (Full Checklist in [`docs/game-roadmap.md`](docs/game-roadmap.md))
* **Grid & Strategy:** Backgammon (with digital dice roller), Gomoku, Dots and Boxes, Tic-Tac-Toe
* **Card & Tile (Hidden-Info / Pass & Play / Network):** Uno, Texas Hold'em Poker, Phase 10, Blackjack, Spades, Hearts, Scrabble, Mahjong, Rummikub, Dominoes
* **Track, Dice & Story:** Ludo / Parcheesi, Yahtzee, Liar's Dice, Snakes and Ladders, Shared Community Wagon / Caravan Trail
* **Hidden-Grid, Deduction & Tabletop:** Clue, The Resistance / Avalon, Catan, Ticket to Ride
* **Casual & Daily Puzzles:** Wordle, Sudoku, Crosswords, Solitaire, Text-Based Choose-Your-Own-Adventure RPGs

## UI & Firmware Rules
1. **Clean HUD:** Never display hardware component names, board titles, or technical specs anywhere on the game UI.
2. **Battery Indicator:** Show only a clean battery level icon and numeric charge percentage in the status bar.
3. **Haptics Over Audio:** All touch confirmations, invalid moves, and turn alerts must route through the DRV2605L haptic driver.

## Repository Navigation
* [`docs/hardware-specs.md`](docs/hardware-specs.md) — Locked hardware BOM, power specs, and enclosure constraints.
* [`firmware/`](firmware/) — ESP32-WROOM-32D C++ source code, drivers, and game engines.
* [`enclosure/`](enclosure/) — Autodesk Fusion 360 CAD models and Bambu Studio PETG-CF print profiles.
* [`supabase/`](supabase/) — Database schemas and edge functions for online matchmaking.
