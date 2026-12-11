# Amuslate OS v1.0 Architecture & Integration Guardrails

## Hardware & UI Contracts
- **Panel:** Good Display `GDEY075T7-T01` (`800x480`, 4-level grayscale: `#FFFFFF`, `#CCCCCC`, `#666666`, `#111111`), zero-scroll UI, static idle screens (`0` refreshes/sec while idle).
- **Touch & Haptics:** `GT911` capacitive touch (`>= 44x44 px` controls); `DRV2605L` + `10x3 mm` coin LRA (`Light Tap = 1`, `Move Confirm = 14`, `Invalid Move = 47`, `Turn Notification = 10`, `Game Over = 52`); audio-free.
- **Compute & Storage:** `ESP32-WROOM-32D` (520 KiB SRAM, no PSRAM, 4 MiB flash with dual OTA slots `app0`/`app1`, `LittleFS` 1,024 KiB, `RTC slow memory` fast-resume, and `U3 microSD` modular packs under `/amuslate/...`).

## Shell and integration

Keep a standalone HAPTICS: ON/OFF toggle and REFRESH control in the top bar with a battery icon and percentage. REFRESH requests a full waveform on hardware. The HTML reference gives visual feedback only. Keep hardware names and technical specifications off player-facing screens.

Use the [canonical architecture](architecture.md) for durable checkpoints, wake-sync and recovery. RTC slow memory accelerates resume across supported sleep cycles. LittleFS provides the durable fallback. The [provisional OS integration contract](https://github.com/mhand82/AmuSlate/blob/docs/os-integration-contract/docs/os-integration-contract.md) defines the boundaries between views, game rules, session state and transport.

The [export manifest](manifests/amuslate_v1_manifest.md) records 28 game designs and expected filenames. Game availability and hardware validation must be established separately. Open the [sample shell](../prototypes/amuslate_os_v1_sample.html) locally in a browser to inspect the reference layout.
