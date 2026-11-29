# Amuslate

Amuslate is a portable, refrigerator-mountable 7.5-inch E-ink tabletop gaming tablet built on the ESP32 platform. Designed for ultra-low power consumption, silent tactile feedback, and seamless solo, local peer-to-peer, and cloud multiplayer sessions.

## Core Features
* **7.5" Capacitive E-Ink Display:** 800×480 resolution with hybrid 4-level grayscale and fast 1-bit partial screen refreshes.
* **Silent Tactile Haptics:** LRA haptic feedback via DRV2605L for touch and move confirmation—no audio buzzers or speakers.
* **Magnetic Mounting:** Side-mounted neodymium cylinder magnets inside a 3D-printed PETG-CF enclosure with an optional sliding tambour screen cover.
* **Multi-Mode Connectivity:** Offline AI opponents, local peer-to-peer play via ESP-NOW, and asynchronous cloud multiplayer backed by Supabase.
* **Persistent State:** Automatic game state saving to LittleFS and RTC memory across deep-sleep cycles.

## Game Library & Milestones
| Game | Current Baseline | Status |
| :--- | :--- | :--- |
| **Chess** | `chess v.1` | Playable baseline (alpha-beta pruning AI, 1-ply/2-ply toggle) |
| **Checkers** | `checkers v.1` | Playable baseline |
| **Othello** | `Othello V.1` | Playable baseline |
| **Connect Four** | `Connect Four V.1` | Playable baseline |
| **Battleship** | `battleship v.01` | Early prototype |
| **Go** | `go v.01` | Early prototype |
| **Prohibition Bootlegger** | Concept / Spec | Oregon Trail-inspired survival & ambush game (Solo Bootlegger, Solo Agent, 2-Player) |

## UI & Firmware Rules
1. **Clean HUD:** Never display hardware component names, board titles, or technical specs anywhere on the game UI.
2. **Battery Indicator:** Show only a clean battery level icon and numeric charge percentage in the status bar.
3. **Haptics Over Audio:** All touch confirmations, invalid moves, and turn alerts must route through the DRV2605L haptic driver.

## Repository Navigation
* [`docs/hardware-specs.md`](docs/hardware-specs.md) — Locked hardware BOM, power specs, and enclosure constraints.
* [`firmware/`](firmware/) — ESP32-WROOM-32D C++ source code, drivers, and game engines.
* [`enclosure/`](enclosure/) — Autodesk Fusion 360 CAD models and Bambu Studio PETG-CF print profiles.
* [`supabase/`](supabase/) — Database schemas and edge functions for online matchmaking.
