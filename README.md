# Amuslate

Amuslate is a portable, refrigerator-mountable 7.5-inch E-ink tabletop gaming tablet concept built around the ESP32 platform. The project targets low power consumption, silent tactile feedback, and solo, local peer-to-peer, and cloud multiplayer play.

> **Implementation status:** Treat this repository as active development, not as a complete or production-ready product. The currently inspected firmware entry point initializes the display, touch controller, and haptic driver and renders a game-selection menu. Its game-selection handler currently logs touch coordinates; it does not yet dispatch into game engines. Connectivity, persistent saves, multiplayer, and the game statuses below must not be assumed implemented solely from this overview.

## Product Goals

These are intended capabilities and design targets; they are not a claim that every feature is currently implemented.

* **7.5" Capacitive E-Ink Display:** 800×480 resolution with hybrid 4-level grayscale and fast 1-bit partial screen refreshes.
* **Silent Tactile Haptics:** LRA haptic feedback via DRV2605L for touch and move confirmation—no audio buzzers or speakers.
* **Magnetic Mounting:** Side-mounted neodymium cylinder magnets inside a 3D-printed PETG-CF enclosure with an optional sliding tambour screen cover.
* **Multi-Mode Connectivity:** Planned offline opponents, local peer-to-peer play via ESP-NOW, and asynchronous cloud multiplayer backed by Supabase.
* **Persistent State:** Planned automatic game-state saving to LittleFS and RTC memory across deep-sleep cycles.

## Game Library & Development Roadmap

The statuses in this table reflect project notes and historical baseline names. They have **not** been independently verified as complete, buildable, or wired into the current firmware entry point.

| Game | Referenced baseline / artifact | Verification status |
| :--- | :--- | :--- |
| **Chess** | `chess v.1` | Historical playable-baseline claim; current integration unverified |
| **Checkers** | `checkers v.1` | Historical playable-baseline claim; current integration unverified |
| **Othello** | `Othello V.1` | Historical playable-baseline claim; current integration unverified |
| **Connect Four** | `Connect Four V.1` | Historical playable-baseline claim; current integration unverified |
| **Battleship** | `battleship v.01` | Early-prototype claim; current state unverified |
| **Go** | `go v.01` | Early-prototype claim; current state unverified |
| **Prohibition Bootlegger** | Spec / concept | Planned design; implementation unverified |

### Planned Backlog

* **Grid & Strategy:** Backgammon (with digital dice roller), Gomoku, Dots and Boxes, Tic-Tac-Toe
* **Card & Tile (Hidden-Info / Pass & Play / Network):** Uno, Texas Hold'em Poker, Phase 10, Blackjack, Spades, Hearts, Scrabble, Mahjong, Rummikub, Dominoes
* **Track, Dice & Story:** Ludo / Parcheesi, Yahtzee, Liar's Dice, Snakes and Ladders, Shared Community Wagon / Caravan Trail
* **Hidden-Grid, Deduction & Tabletop:** Clue, The Resistance / Avalon, Catan, Ticket to Ride
* **Casual & Daily Puzzles:** Wordle, Sudoku, Crosswords, Solitaire, Text-Based Choose-Your-Own-Adventure RPGs

## UI & Firmware Rules

1. **Clean HUD:** Never display hardware component names, board titles, or technical specs anywhere on the game UI.
2. **Battery Indicator:** Show only a clean battery level icon and numeric charge percentage in the status bar.
3. **Haptics Over Audio:** All touch confirmations, invalid moves, and turn alerts must route through the DRV2605L haptic driver.

## Build

The PlatformIO project is in `firmware/`. From the repository root, install PlatformIO and run:

```sh
python -m pip install platformio
pio run -d firmware
```

The same build command is run by GitHub Actions on pushes and pull requests that affect firmware or its build configuration. No physical hardware test is implied by a successful CI build.

For local credentials, copy `firmware/include/secrets.h.example` to `firmware/include/secrets.h` and replace the placeholders locally. The real `secrets.h` is ignored by Git; never commit it or put service-role keys in firmware.

## Repository Navigation

* [`docs/hardware-specs.md`](docs/hardware-specs.md) — Hardware BOM, power specs, and enclosure constraints.
* [`firmware/`](firmware/) — ESP32 C++ firmware and PlatformIO project.
* [`prototypes/`](prototypes/) — Standalone UI prototypes, separate from firmware.
* [`web-portal/`](web-portal/) — Browser-based portal, separate from firmware.
* [`enclosure/`](enclosure/) — CAD models and 3D-print assets.
* [`supabase/`](supabase/) — Intended location for database schemas and edge functions; verify that migrations and functions exist before assuming cloud infrastructure is configured.
