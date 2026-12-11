# Amuslate OS v1.0 — Button Functions & End-to-End System Flow

## 1. Visual & Hardware Design Baseline
* **Display:** 800×480 zero-scroll 4-level grayscale E-Ink (`#FFFFFF`, `#CCCCCC`, `#666666`, `#111111`), zero hardware chip/model labels on screen.
* **Touch & Haptics:** GT911 capacitive touch targets (minimum 44×44 px on primary navigation/actions) paired with DRV2605L LRA tactile pulses when `HAPTICS: ON`.
* **Idle Refresh Rule:** Turn cues (`YOUR TURN` badge and game-card corner markers) remain 100% static while idle (`0` refreshes/sec) and only trigger localized partial refreshes when state changes.

---

## 2. Complete Button Reference (By Screen Zone)

### A. Opening Menu (Power-On / Boot & Wake Overlay)
| Button | Function |
| :--- | :--- |
| **ENTER MAIN MENU →** | Dismisses the Opening Menu with a full ghost-clearing E-Ink refresh and loads the Home Game Launcher (`LIBRARY`). |
| **RESUME LAST MATCH** | Bypasses the launcher and restores the last foreground match directly from RTC slow memory into the Game Arena. |

### B. Persistent Top Status Bar (Always Visible)
| Button / Element | Function |
| :--- | :--- |
| **AMUSLATE + Status Badge** | Shows the brand title alongside the live view and active player display name (e.g., `HOME · ALEX`). |
| **Envelope Alert (`Messages`)** | Displays unread message count; tapping opens the `ACCOUNT` Messages & Quick Replies hub. |
| **Outlined Knight Alert (`Invites`)** | Displays pending match invites; tapping opens `ACCOUNT` Game Invites (`ACCEPT` / `DECLINE`). |
| **Clock Alert (`Your Turn`)** | Displays the count of concurrent matches awaiting your move; tapping jumps straight to the `ACTIVE` Turn Hub. |
| **HAPTICS: ON / OFF** | Standalone tactile feedback toggle (no extra haptic status notes). |
| **REFRESH** | Triggers a full-waveform E-Ink refresh flash to clear any residual ghosting. |
| **Battery Icon + %** | Clean charge readout (e.g., `94%`) without hardware model strings. |

### C. Left Navigation Rail
| Button | Function |
| :--- | :--- |
| **LIBRARY (`ALL GAMES`)** | Opens the Main Menu game catalog with Front-Menu Wi-Fi, category tabs, and paged 2×3 game grid. |
| **ACTIVE (`TURN HUB`)** | Opens the zero-scroll concurrent matches list showing `YOUR TURN` vs. `WAITING`, checkpoint tier, and one-tap `RESUME`. |
| **PLAY MODE** | Cycles visible games by play topology: `ALL MODES` → `Single Screen` (1P / Pass & Play) → `Local Network` (ESP-NOW) → `Amuslate Network` (Supabase). |
| **ACCOUNT** | Positioned directly above `SYSTEM`. Houses Messages, Game Invites, `STAY LOGGED IN` checkbox, `SWITCH USER` (PIN), and `LOG OUT`. |
| **SYSTEM** | Houses the quitable System Tutorial (options tour + Tic-Tac-Toe practice round), hardware/checkpoint summary, `FULL REFRESH`, and `SLEEP CONSOLE`. |

### D. Main Menu (`LIBRARY`) Controls
| Button | Function |
| :--- | :--- |
| **Wi-Fi `SCAN`** | Scans nearby access points with signal strength and open/locked status for quick connection. |
| **Wi-Fi `ADD HIDDEN`** | Opens an 800×480 E-Ink keypad to enter and save a hidden network SSID. |
| **Category Ribbon (`ALL`, `♥ FAVORITES`, etc.)** | Filters the library by `ALL`, `♥ FAVORITES`, `STRATEGY`, `CARD & TILE`, `DICE & STORY`, `TABLETOP`, or `PUZZLES` without vertical scrolling. |
| **Game Card (Body)** | Opens that game's Pre-Game Setup Modal (topology, 3-tier AI: `Beginner` / `Intermediate` / `Pro`, and rules). |
| **Heart Button (Lower-Right of Card)** | Toggles a game in or out of `♥ FAVORITES` (outline heart → filled `#111111` heart). |
| **◀ PREV / NEXT ▶** | Page-turning footer buttons replacing scrollbars for clean E-Ink partial updates. |

### E. Active Game Arena & Modals
| Button | Function |
| :--- | :--- |
| **PLAY VALID MOVE / TEST INVALID MOVE** | Commits a valid move to RTC/LittleFS outbox (updating turn cues) or demonstrates invalid-move rejection. |
| **HIDE / PEEK & TAP TO REVEAL HAND** | Single-screen Pass-and-Play privacy shield that conceals private hands/racks between turns. |
| **MESSAGES** | Opens the in-game quick-reply drawer (`Good move!`, `Congrats!`, `Thoughts?`, `Nice play!`). |
| **+ INVITE** | Invites another player into an open match seat. |
| **MOVE LOG** | Displays the chronological move history for the active match. |
| **FINISH MATCH** | Completes the match, checkpoints results, and provides a clean `MAIN MENU` return button. |
| **QUIT GAME** | Opens creator exit options: `KEEP PLAYING`, `QUIT FOR ME (AI SUB-IN)` (hands seat to Intermediate AI), or `END FOR ALL`. |

---

## 3. How Everything Flows Together (End-to-End Lifecycle)
1. **Cold Boot / Wake (`Opening Menu`):** Powering on mounts RTC slow memory and LittleFS. The user chooses either **ENTER MAIN MENU →** or **RESUME LAST MATCH** (fast-restoring the active game from RTC memory).
2. **Browsing & Filtering (`Main Menu`):** On the Home Launcher, the player can connect Wi-Fi via **SCAN** / **ADD HIDDEN**, filter games by **PLAY MODE** or **♥ FAVORITES**, spot `YOUR TURN` corner markers, and tap any game card to configure **3-Tier AI** (`Beginner`, `Intermediate`, `Pro`) or multiplayer seats before tapping **START MATCH**.
3. **Concurrent Match Management (`ACTIVE Hub` → `Game Arena`):** Because players can hold multiple concurrent games (e.g., Chess with Mason and Chess with Brooke), tapping the top-bar **Clock** badge or **ACTIVE** rail button shows every ongoing match. Tapping **RESUME** checkpoints the outgoing foreground game to LittleFS before loading the selected match into the Arena.
4. **In-Game Play, Privacy & Messaging:** Inside the Arena, Pass-and-Play matches enforce the **Privacy Shield** between seats, players can send one-tap **Quick Replies**, and match creators can hand their seat to **Intermediate AI** on quit without ruining the game for others.
5. **Session Security & Deep Sleep (`ACCOUNT` & `SYSTEM`):** In **ACCOUNT**, checking **STAY LOGGED IN** preserves the signed-in user across sleep cycles; unchecking it automatically logs out on **SLEEP CONSOLE** and requires 4-digit PIN sign-in upon **WAKE CONSOLE**.
