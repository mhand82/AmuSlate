# Amuslate UI/UX Design & Interaction Guidelines

All games and system screens on Amuslate must conform to these layout, feedback, and rendering standards established during the `chess v.1` baseline approval.

---

## 1. Display & Viewport Constraints
* **Resolution:** Fixed `800 × 480` pixels (`GDEY075T7-T01` landscape orientation).
* **Zero Scrolling:** Every screen, menu, modal, and game board must fit completely within `800 × 480` without vertical or horizontal scrolling.
* **Color & Contrast:** High-contrast 1-bit black/white for active gameplay and partial refreshes; reserve 4-level grayscale for static menus, board shading, and splash screens.

---

## 2. Clean HUD & Status Bar Policy
* **No Hardware Branding:** Never display microcontroller names (`ESP32`), display model numbers, sensor titles, or technical build specs anywhere on screen.
* **Mandatory Status Elements:** Display a clean battery level icon and numeric charge percentage (`e.g., 84%`) in the top status bar, paired only with game-relevant context (active turn, difficulty tier, or network room code).

---

## 3. Approved Screen Layout (`chess v.1` Standard)
* **Left-Aligned Board & Left-Side Menus:** Position the primary game board shifted left to maximize touch ergonomics and keep navigation controls grouped cleanly on the left-side rail (`180px` width).
* **Standard Game Controls:**
  * **Pre-Game Setup:** Mode selector (`P1 vs AI` or `2-Player`), AI difficulty tiers (`Beginner`, `Intermediate`, `Pro`, `Master`), and 2-Player connection modes (`Single Screen`, `Local Network` via ESP-NOW, `Amuslate Network` via Supabase).
  * **In-Game Rail:** `Settings`, `Move Log`, `Undo` (with confirmation prompt), and `Quit`.
* **Touch Targets:** Minimum `44 × 44 px` hitboxes with `160 ms` debounce for reliable `GT911` capacitive finger input.

---

## 4. Haptic-Only Feedback Standard
* **No Audio Output:** Amuslate omits speakers and buzzers. All UI confirmations route exclusively through the `DRV2605L` Linear Resonant Actuator (LRA).
* **Event Mapping:**
  * **Piece / Button Selection:** Light crisp click (`Effect 1`).
  * **Valid Move Confirmed:** Strong crisp confirmation (`Effect 14`).
  * **Invalid Move / Rejected Tap:** Double-buzz alert (`Effect 47`).
  * **Opponent Turn Ready (ESP-NOW / Supabase):** Distinct double-click (`Effect 10`).
  * **Game Over / Win / Loss:** Pulsing alert (`Effect 52`).

---

## 5. E-Ink Refresh & Ghosting Hygiene
* **Partial Refreshes (`1-bit`):** Use fast partial window updates for piece movement, button presses, and turn indicators.
* **Full Waveform Refresh:** Trigger a full screen clear every `8` partial refreshes (or upon opening/closing modal dialogs) to eliminate E-ink ghosting.
