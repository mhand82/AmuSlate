# Amuslate Hardware Specifications

This document serves as the single source of truth for Amuslate's physical components, electrical architecture, and mechanical constraints. All firmware and CAD revisions must conform to these locked specifications.

## 1. Compute & Companion Stack
* **Primary Microcontroller:** ESP32-WROOM-32D
* **Companion / Expansion Boards:**
  * `ESP32-L`
  * `ESP32-FTS02` (includes onboard microSD storage slot for assets, saves, and logs)
* **Shared Buses:**
  * **I2C Bus:** Shared between the GT911 capacitive touch controller and the DRV2605L haptic driver.
  * **SPI Bus:** Dedicated to the 7.5" E-ink display and microSD storage (manage chip-select lines and paged display buffers carefully within WROOM-32D SRAM limits).

## 2. Display & User Interface Hardware
* **Display Panel:** Good Display `GDEY075T7-T01`
  * **Size:** 7.5 inches
  * **Resolution:** 800 × 480 pixels
  * **Touch Layer:** Pre-bonded `GT911` capacitive touch panel
* **Haptic Feedback:** `DRV2605L` haptic motor driver paired with a Linear Resonant Actuator (LRA)
  * **Audio Policy:** Zero audio output components. Haptics provide all tactile confirmation.

## 3. Power & Charging
* **Battery:** YDL 3.7V `3000mAh` LiPo cell
* **Charging Port:** 6-pin USB-C female breakout board
* **Power Management:** Deep-sleep state preservation using RTC slow memory for active session metadata and LittleFS / microSD for full board states.

## 4. Enclosure & Mechanical Specs
* **Material:** PETG-CF (Carbon Fiber reinforced PETG), sliced in Bambu Studio
* **CAD Environment:** Autodesk Fusion 360
* **Mounting Magnets:** `1" × 1/4"` cylinder neodymium magnets spaced along the side walls for secure vertical refrigerator mounting
* **Screen Protection:** Optional sliding 3D-printed tambour cover integrated into the outer shell profile

## 5. Firmware & AI Development Constraints
* **No On-Screen Hardware Branding:** Screen layouts must omit microcontroller, display, or sensor model names.
* **Status Bar Content:** Display only the battery level icon, charge percentage, and game-relevant HUD elements (turn indicator, difficulty, or room code).
* **Memory Discipline:** Because the ESP32-WROOM-32D lacks Octal PSRAM, display framebuffers must use paged rendering or 1-bit partial-refresh buffers alongside staggered Supabase network syncs.
