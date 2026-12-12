# AmuSlate project checkpoint · December 12, 2026

Start here for console OS and UI work or the enclosure. This snapshot is on GitHub branch `checkpoint/console-os-20261212`, based on the firmware development branch. It preserves the tested staging configuration and is a development baseline.

## Console and OS

- The physical console had the **staging browser-pairing build** installed at disconnect. Application SHA-256 `378F7FA52329E8959AF0D911D7CA1C3B3822A94758F031781F74404F273EE134`. Source is in [prototypes/console-os](../prototypes/console-os), using PlatformIO environment `esp32dev-amuslate-prototype`. The local physical-install image and logs are in `hardware-diagnostics/reports/staging-pairing-release-20261212/`. The earlier regular fast-open image is in `hardware-diagnostics/reports/online-fast-open-release-20261212/` and has application SHA-256 `7256046D6B852CCBDFFB7535EE6898D9F7B29B650BB7F4C6EABFA5393D1047F1`.
- Final serial response on COM6 at 115200 with DTR and RTS disabled was `OS_PROTOTYPE STATUS sd=1 wifi=2 saved=1 touch=1 revision=48 board=---------`. This is a status snapshot. The completed staging save readback below is a separate check.
- The console includes a prototype home screen, local Tic-Tac-Toe, SD-backed saves, Wi-Fi, onboarding and pairing, sleep and check-in, and OTA trial health checks. Start the finished OS UI effort with one coherent Home → Library → launch → Home → resume path. Verify everyday settings and recovery from the production-style UI. Preserve single-tap handling, PIN dots, batched keypad redraws, and full E-ink refreshes at natural breaks.
- Physical signed pack activation, OTA acceptance and rollback, and wake/check-in have prior bench evidence. Battery and haptics are deferred to final assembly. See [beta readiness](beta-readiness.md) for test scope and [hardware pin evidence](hardware-pin-evidence.md) for stack details.

## Website and backend

- The [website source](../prototypes/console-website) includes the browser-assisted pairing flow. The [hosted staging preview](https://console-pairing.amuslate-preview.pages.dev/player#online-table) uses [Amuslate Crossplay Staging](https://supabase.com/dashboard/project/eiqhoyihkovotqythwmp). Keep this distinct from the production Supabase project.
- Supabase staging lists `device-check-in` v2, `console-pair` v1, and `console-time` v1 as active. The migration ledger includes matchmaking `20261211224258`, initial schema `20261211234636`, device security and match RPCs `20261211234656`, check-in safeguards `20261211234701`, check-in receipts `20261211234710`, and console pairing `20261212192228`. The [pairing SQL](../supabase/review-drafts/console-pairing.sql) captures the applied staging logic. Migration IDs assigned by staging can differ from source filenames. Check the ledger before applying SQL to any environment.
- The staging private clock-signing key stays in the Supabase Edge Function secret `AMUSLATE_CLOCK_PKCS8`. The console source contains the verification key and public staging client configuration. Test accounts, pairing codes, and raw serial logs are outside this source checkpoint.
- Hardware verification covered pairing through the browser, a Wi-Fi drop after queuing a move, one accepted receipt after reconnect, and a completed save read after reboot. Staging match `6af5eb25-b4eb-4619-b99f-7ba41b6d71bd` read back `XXOOXXXOO` at revision 10 with acknowledged revision 10. The earlier fast-open bench run measured four automatic-reply exchanges at 7.10, 7.14, 7.02, and 8.82 seconds. Those timings belong to that run.

## Enclosure handoff

- Begin with the [existing enclosure files](../enclosure) and confirm they match the design you want to revise. The current stack and ribbon orientation should drive fit. Check top and side clearances, USB plug clearance, and cable routing with the real stack before finalizing the case.
- Leave USB accessible with the enclosure assembled. Plan access to the microSD and to boot/reset or the board as needed for recovery. A removable back lets the screen stay supported during service. The hardware pin notes identify the separate e-paper and touch ribbons, the FTS02 adapter, and the ESP32 board. Confirm physical measurements on the actual build.
