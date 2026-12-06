# Handoff 1 infrastructure checkpoint

Status: development only; not approved for release.

- Preserve Revision 3 baseline and cumulative Revision 5 corrections.
- Gemini owns initial Handoff 2 development; reconcile interfaces before integration.
- Firmware target: ESP32-WROOM-32D without PSRAM; native four-level 800x480 grayscale, six 80-row pages.
- CI initially builds the existing firmware; a successful build is not evidence of Revision 5 acceptance until that source is integrated.
- Do not merge into main until target compilation, regression tests and required hardware gates are recorded.
- Public repository: never commit Wi-Fi credentials, service-role keys, signing keys or device secrets.

## Supabase planning
Initial audit: public schema empty, migration history empty, security advisor returned no lints. This is not a security certification.
Reconcile existing companion authentication and OS integration contracts before defining schema.
Proposed domains: account identity, device pairing, game saves, sync conflicts, multiplayer, release metadata and privacy consent.
Require explicit ownership policies, least privilege, cross-account denial tests, and migration review in a non-production environment before deployment.
No live schema changes authorized by this checkpoint.
