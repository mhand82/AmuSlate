# Backend development progress

## 2026-12-08 — seat invariant draft
Historical consolidated multiplayer runtime run 47635153143: postgres job success independently retrieved. Seat invariant draft has passed isolated SQL runtime; it is NOT deployable.
- 9c370247cc7328db5062a951efd8d1661747a839: revoke direct client match/player INSERT and add unique non-null user per match.
- 65ab1cef81075352d8c9184015b63bd1eb68e95a: regression assertions for privileges, duplicate human seats and multiple AI seats.
- 3ee1e26c69dd18ef0b994635d2c309f6c0ce31ce: wire both into isolated SQL CI.
- CI observation immediately after workflow commit: [{"id":48054845444,"status":"in_progress","conclusion":null}]. Subsequent verification on 2026-12-08: run 48054845444, job 147437594882, completed successfully; schema/draft application and runtime assertions both succeeded. This does not validate hosted Supabase or the missing creation RPC.
- This draft intentionally disables direct creation until authorized creation and invitation acceptance RPCs exist. Do not deploy. Existing duplicate data must be reviewed, never silently removed.
- Next: atomic creator bootstrap, game mode and player limits, invitation acceptance by intended user, individual/group eligibility and restriction change semantics, retry contract, pending quit/AI transitions. Then admin audit, account deletion, pairing/revocation, location consent, cloud saves and browser/console contracts.
- Preserve offline play, non-PSRAM ESP32-WROOM-32D, native four-level grayscale, responsive browser and separate admin portal. No hosted changes or firmware ZIP/Gemini review performed.
