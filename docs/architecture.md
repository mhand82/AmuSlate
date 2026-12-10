# Amuslate OS Architecture

## Display and rendering contract

The primary display is an 800×480 E-Ink panel with four grayscale levels. Treat it as a constrained, reflective, slow-refresh surface rather than a conventional LCD:

- Design all screens for the fixed 800×480 landscape canvas.
- Use only the four supported grayscale levels; avoid assumptions about full-color assets or gradients.
- Prefer high-contrast shapes, clear typography, generous touch targets, and stable layouts.
- Use fast 1-bit partial refreshes for small, high-priority changes where the panel and driver support them.
- Use four-level grayscale/full refreshes for screens or regions that need tonal detail, while minimizing ghosting and unnecessary full refreshes.
- Keep transient animations and redraws sparse. The interface must remain legible without relying on color, sound, or rapid frame updates.
- Keep hardware component names and technical specifications out of player-facing UI. Battery status is a simple icon and numeric percentage.

## Local checkpoint and persistence tiers

Checkpoint writes should be selected by durability need, write cost, and available capacity. The tiers are complementary, not interchangeable.

1. **RTC memory — volatile fast checkpoint.** Store only the smallest state needed to resume immediately across deep-sleep cycles when RTC retention is available: active game/session identifiers, compact turn state, wake reason, and a version/checksum. Assume loss on power removal, reset conditions, or incompatible firmware changes. Never treat RTC memory as the sole durable copy.
2. **LittleFS — durable local checkpoint.** Persist the canonical device-local game state, settings, and recovery metadata. Use versioned records, integrity checks, and an atomic write strategy (write temporary file, flush/close, then replace the prior record where supported). Validate schema/version before restoring and preserve a known-good checkpoint until the new one is verified.
3. **U3 microSD — optional high-capacity tier.** Use a U3-rated microSD card for larger datasets, archives, expanded game assets, and longer histories where the hardware build includes the socket/card. Treat removable media as optional and potentially absent or corrupt. Do not block core offline play on SD availability. Use bounded writes and integrity/version metadata.

A restore should prefer the newest valid checkpoint while retaining a fallback. Reconcile RTC state with LittleFS metadata before accepting it; import SD content only after validating its format and integrity. Cloud state is a synchronization source, not a replacement for a safe local checkpoint.

The local save manager writes a bounded JSON payload and versioned CRC-32 footer to a staging file. It reads and parses the complete record before promotion. Two atomic LittleFS renames retain the previous valid checkpoint through an interrupted replacement. Loads prefer the current save, then the previous save, then a valid temporary file left by older firmware. The JSON payload stays readable by the legacy loader. Normal mounting leaves existing flash intact after an error. Game-specific schema validation, RTC reconciliation, and cloud synchronization are separate from this file format.

## Wake-sync bursts and low-power operation

The device should spend most of its lifetime asleep. On wake:

1. Read the wake reason and validate the compact RTC checkpoint.
2. Restore the UI/game from RTC when valid; otherwise recover from the newest valid LittleFS checkpoint.
3. Perform only necessary local input, rendering, and checkpoint work.
4. If connectivity is available and synchronization is due, perform a short bounded network burst: connect, authenticate using a device-appropriate client credential, exchange queued state, record acknowledgements, and disconnect.
5. Persist the sync cursor/acknowledgement locally before returning to sleep.

Use explicit timeouts, retry limits, backoff, and payload bounds. Network failure must not prevent offline play or destroy pending local moves. Queue outbound events durably before transmission; make server operations idempotent so a retry cannot duplicate a move or match result. Never embed Supabase service-role/secret keys in device firmware.

## Lost-device and check-in flow

The silent owner-triggered lost-device workflow, next-wake Wi-Fi scan, change-only location alerts, bounded LittleFS breadcrumbs, privacy constraints, and required backend gaps are specified in [Lost-device and check-in flow](lost-device-check-in.md). This is a design contract; it is not deployed by the initial schema alone.

## Dual-partition OTA guardrails

Use the ESP32 dual-OTA-partition model with a known-good rollback target:

- Download firmware only over an authenticated, integrity-checked channel and verify the image signature/hash before selecting it for boot.
- Do not overwrite the currently running known-good partition during an update.
- Write the candidate image to the inactive OTA partition and verify its size, format, and cryptographic integrity.
- Switch the boot target only after validation. Mark the new image valid only after startup self-tests pass (critical peripherals, storage compatibility, and core application initialization).
- If boot or self-tests fail, allow the bootloader rollback path to return to the previous known-good image.
- Keep persistent data migrations backward-compatible where practical; never make an irreversible filesystem/schema change before the new firmware is confirmed healthy.
- Require adequate battery/power before starting an update, and never begin OTA during an active game-state write.
- Retain a recovery procedure for interrupted downloads, corrupted images, and exhausted retry attempts.

## Cloud boundary and trust model

Supabase provides cloud persistence and asynchronous multiplayer coordination. The ESP32 is an untrusted client: authorization belongs in PostgreSQL privileges and RLS policies. Public client keys may be used only with appropriately restrictive RLS. Service-role and secret keys must remain server-side. Match membership and administrator status must be derived from trusted database records, not client-supplied claims.

## Related references

- [Hardware specifications](hardware-specs.md)
- [UI/UX guidelines](ui-ux-guidelines.md)
- [Game roadmap](game-roadmap.md)
- [Backend deployment and RPC guide](backend-deployment.md)
