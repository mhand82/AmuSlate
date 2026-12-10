# AGENTS.md — Amuslate Project Rules

## 1. Project Overview
**Amuslate** is a portable, refrigerator-mountable 800×480 grayscale E-ink tabletop game console paired with a browser-based web portal for account holders.
- **Project Name:** Always refer to this project as **Amuslate** (never use legacy working titles).
- **Hardware Target:** ESP32-WROOM-32D / ESP32-S3, Good Display `GDEY075T7-T01` (7.5" 800×480 E-ink), `GT911` capacitive touch, `DRV2605L` haptic driver, 3000mAh LiPo battery, 6-pin USB-C breakout, and side-mounted 1"×1/4" cylinder neodymium magnets.
- **Cloud & Persistence:** Local atomic JSON saves on LittleFS (`/saves/<game_slug>.json`) and cloud account/match sync via **Supabase**.

## 2. Strict Folder Layout & Platform Separation
Keep C++ firmware, HTML prototypes, live web portal code, and CAD files strictly separated so PlatformIO builds and web deployments never conflict.

- **NEVER** place `.html`, `.css`, `.js`, `.f3d`, or `.stl` files inside `firmware/`.
- **NEVER** place `.cpp` or `.h` firmware source files inside `prototypes/` or `web-portal/`.
- Porting a game between platforms means maintaining matching rules and JSON state schemas in both `firmware/src/games/<game>.cpp` (C++) and `web-portal/games/<game>.html` (browser), while keeping `prototypes/html/` for standalone 800×480 UI testing.
- Do not delete, rename, or overwrite existing files or game baselines (`chess v.1`, `checkers v.1`, `Othello V.1`, `Connect Four V.1`, `battleship v.01`, `go v.01`) unless explicitly instructed.

## 3. UI & UX Design Rules (Mandatory)
Apply these rules to **every** game screen, menu, C++ E-ink renderer, and HTML prototype:
1. **No Hardware Specs or Internal Titles on Screen:** Never render hardware model names, chip identifiers, display resolutions, board names, firmware strings, or debug specs (e.g., `ESP32`, `GDEY075T7`, `800x480`, `DRV2605L`) anywhere in the UI.
2. **Minimalist Status HUD (Battery Only):** The only system hardware indicator allowed on screen is a **battery level icon and charge percentage**.
3. **Haptics Over Audio:** Do not add sound effects, buzzers, or audio alerts. Confirm touch inputs, illegal moves, and turn changes using **tactile haptic feedback** (`DRV2605L` in firmware; visual/subtle feedback in browser prototypes).
4. **E-ink Contrast & Geometry:** Design for an 800×480 4-level grayscale E-ink canvas with clean high-contrast shapes, generous touch targets (`GT911`), and minimal unnecessary full-screen flashes.

## 4. Security & Build Hygiene
- **Never commit secrets:** Wi-Fi credentials, Supabase URLs, and anon/service keys belong only in `firmware/include/secrets.h` (gitignored) or environment variables. Only `firmware/include/secrets.h.example` may be committed.
- **Cloud-build safe:** Ensure `firmware/` compiles cleanly in headless CI (GitHub Actions) even when `secrets.h` is absent (use `#if __has_include("secrets.h")` fallbacks).
- **Shared Save Schema:** Both C++ firmware and the web portal must read and write compatible JSON board states (`game_slug`, turn indicator, board array/FEN, move history, timestamps) for seamless Supabase sync.
