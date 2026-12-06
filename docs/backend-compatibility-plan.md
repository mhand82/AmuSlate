# Amuslate Backend Compatibility and Deployment Plan

**Status:** Compatibility plan / not deployed  
**Last reviewed:** 2026-12-05  
**Related:** [OS Integration Contract](os-integration-contract.md), [Backend Deployment](backend-deployment.md), [Architecture](architecture.md)

## 1. Current baseline

The repository currently contains two committed migrations and two Edge Functions:

- `20261205000001_amuslate_initial_schema.sql`
- `20261205000002_device_security_location_and_match_rpcs.sql`
- `device-check-in`
- `dispatch-location-alerts`

Repository documentation states these migrations have **not** been applied to a hosted Supabase project. No project has been selected/linked in this workflow, and deployment/runtime verification has not been completed. Do not infer that a successful Git commit means the database or functions are live.

## 2. Compatibility boundary for the OS

The OS/game engine owns game rules and produces validated transitions. Supabase stores and coordinates asynchronous match state. The UI owns view routing and presentation. Device firmware is an untrusted client.

The current backend is compatible with a client that:
- Authenticates as a Supabase user for match RPCs.
- Reads only rows allowed by the current RLS policies.
- Submits a bounded public-state JSON object with an expected integer version and next active seat.
- Keeps private state scoped to the authenticated player.
- Handles stale-version conflicts by fetching the latest match and reconciling through the game engine.
- Queues outbound work locally and tolerates offline periods.

The current backend is **not yet** a general device-token match API. Device bearer tokens are used by trusted Edge Function check-in, while `submit_move` and `quit_match` are granted to `authenticated`. Do not call these match RPCs from unauthenticated ESP32 code with a device token.

## 3. Existing match RPC contract

### `submit_move`

Arguments:
- `p_match_id uuid`
- `p_expected_version integer`
- `p_public_state jsonb`
- `p_next_active_seat integer`
- `p_private_state jsonb default null`

Behavior:
- Requires `auth.uid()`.
- Locks the match row and verifies it is active.
- Rejects a version mismatch with SQLSTATE `40001` / `stale_match_version`.
- Verifies the authenticated user is the active player at the match's active seat.
- Verifies the next seat is active.
- Writes public state, changes active seat, increments version.
- Optionally upserts private state for the authenticated user.

Limits:
- Public state must be a JSON object no larger than 16 KiB by `pg_column_size`.
- Private state must be a JSON object no larger than 8 KiB.
- Direct UPDATE privileges on `matches` and `match_players` are revoked from authenticated clients.

Important design limitation: this RPC accepts the already-computed next state. It does not execute or validate game-specific move rules. The device/game engine must validate locally before submission. If stronger server-side game-rule enforcement is needed, design a separate trusted game action endpoint/function and do not treat the current RPC as doing that work.

### `quit_match`

Arguments:
- `p_match_id uuid`
- `p_mode text default 'self'`

Behavior:
- Requires authentication and match membership.
- Non-creator can only choose `self`.
- Creator may choose `self` (replace own seat with intermediate AI) or `end` (cancel for everyone).
- Increments match version.

## 4. Device check-in and lost-device compatibility

The current check-in endpoint is a separate device-credential path:

- `POST /functions/v1/device-check-in`
- Header: `x-device-token`
- Payload includes device ID, observation time, battery, Wi-Fi AP observations, and optional nearby units.
- SSID/name fields are rejected; scan bounds and BSSID/RSSI validation are enforced.
- Raw Wi-Fi observations are retained only when tracking is enabled and a lost/one-shot request condition applies.
- Backend directives include a silent flag; firmware must not add a sound/haptic or player-facing lost-mode alert.

The location feature is consent-gated. Location tracking defaults off unless explicitly enabled; lost mode cannot override opt-out. A next-wake request is one-shot, and ongoing lost-mode scans are wake-bounded rather than continuous. The provider adapter and alert webhook require secrets and external configuration; without them, check-in may succeed without resolving a location or delivering alerts.

This endpoint does not provide game-match synchronization. Keep the two protocols distinct.

## 5. OS-to-backend adapter responsibilities

Implement a narrow repository interface in firmware/application code rather than letting views call Supabase directly.

Suggested interface (names are illustrative):

```ts
interface MatchRepository {
  fetchMatch(matchId: string): Promise<MatchSnapshot>;
  submitMove(input: {
    matchId: string;
    expectedVersion: number;
    publicState: object;
    nextActiveSeat: number;
    privateState?: object;
    actionId: string;
  }): Promise<MoveAcknowledgement>;
  quitMatch(matchId: string, mode: "self" | "end"): Promise<QuitAcknowledgement>;
}
```

The current SQL RPC does not accept `actionId`. Treat it as a client-side outbox/deduplication identity for now; if end-to-end server idempotency is required, add a future migration with a unique action ledger and transactional dedupe. Do not silently assume the existing RPC deduplicates repeated calls.

Adapter requirements:
1. Convert engine snapshots to the exact JSON public/private object shapes agreed by the game engine.
2. Enforce payload budgets before network transmission.
3. Pass the exact last acknowledged backend version as `p_expected_version`.
4. Map SQLSTATE and error message to typed outcomes: stale version, not your turn, inactive match, invalid next seat, authentication/membership failure, transient transport failure.
5. On success, persist returned `version` and `active_seat` before clearing the matching outbox item.
6. On stale version, fetch latest state and invoke engine reconciliation; never auto-submit the same stale payload.
7. Keep credentials out of UI models, logs, screenshots, crash reports, and checkpoint JSON.

## 6. Backend gaps to resolve before production

| Gap | Why it matters | Required decision/action |
|---|---|---|
| No server-side game-rule validation | Client could submit an invalid but structurally valid next state if compromised | Decide whether trusted game rules run server-side; otherwise document trust model and anti-cheat limits |
| No action idempotency ledger for `submit_move` | Retry after a lost response can encounter a stale version without knowing whether the first request committed | Add unique client action ID and transactional result ledger in a future migration, or implement safe fetch-and-compare reconciliation |
| No device-token match endpoint | Current match RPC requires authenticated user JWT | Decide whether matches are user-authenticated only or add a narrowly scoped trusted device endpoint |
| No Auth-to-profile trigger | Signup may not create `profiles` row | Add a carefully tested trigger or ensure trusted signup workflow creates profile |
| No token rotation/revocation RPC | Lost/compromised device token needs revocation and replacement | Design owner/operator-only rotation flow and audit events |
| Geolocation provider is generic | Provider request/response and coverage vary | Select provider, review privacy/retention/cost, and test adapter |
| Alert webhook is generic | No actual notification channel configured | Select provider, configure scheduler and idempotent webhook |
| Raw BSSID retention cleanup | Wi-Fi observations are sensitive operational data | Set explicit retention window and automated deletion job |
| Device credential at-rest protection | Bearer token compromise permits device check-in | Implement protected storage and revocation/rotation |
| No deployed environment verified | SQL/functions may fail at runtime despite valid source | Apply to disposable dev project and execute acceptance tests |

## 7. Supabase deployment sequence

Do this only after a development project is deliberately selected:

1. Confirm project owner, project ref, region, billing/compute, and environment purpose. Use a disposable development project first.
2. Verify current CLI version with `supabase --version` and inspect `supabase --help`. CLI v3 is local-first and has changed command behavior; do not copy old v2 assumptions blindly.
3. Review current Supabase changelog and the project's Data API exposure settings. New public tables are no longer automatically exposed by default; verify required table grants/exposure explicitly. Keep RLS enabled and restrictive.
4. Back up any non-disposable database. These migrations are intended for a new project; do not replay them against a database with overlapping objects without a schema diff/review.
5. Apply migrations in timestamp order in a development environment. Review the SQL diff/plan before any hosted write.
6. Deploy Edge Functions only after setting server-side secrets from a private local environment. Never commit real values.
7. Configure Wi-Fi geolocation provider, alert webhook, and scheduler only if those features are being enabled.
8. Run SQL, RLS, RPC, Edge Function, and device protocol acceptance tests.
9. Review Supabase Security Advisor and function logs; verify least privilege and no exposed secret material.
10. Record project ref/environment, migration versions, deployed function versions, test results, and rollback/recovery plan in a private operations record (never store passwords/API secrets in Git).

## 8. Verification plan

### Database and authorization
- Fresh database migration applies cleanly in timestamp order.
- Anonymous role cannot execute owner or match RPCs.
- Authenticated non-member cannot read or mutate another match.
- Authenticated non-active player cannot submit a move.
- Active player can submit valid bounded state and version increments once.
- Stale version returns the expected conflict and does not overwrite newer state.
- Private state is readable only by its owner under RLS.
- Direct table UPDATE remains denied.
- Quit permissions match creator/non-creator rules.

### Device functions
- Invalid/missing device token is rejected before provider lookup.
- Valid token check-in succeeds with bounded payload.
- Invalid BSSID/RSSI, oversized AP arrays, and SSID fields are rejected.
- Tracking opt-out prevents raw scan retention and location resolution.
- Mark-found clears lost/one-shot directives at next check-in.
- Dispatch endpoint rejects missing/invalid dispatch secret and handles idempotency key correctly.

### Firmware/application integration
- Device does not call authenticated match RPCs without a valid user session.
- Network failures preserve the local pending action.
- Successful response persists server version before outbox removal.
- Stale conflict fetches current state and enters engine reconciliation.
- Duplicate response/retry does not duplicate semantic event or haptic cue.
- Deep-sleep wake restores pending sync work without replaying completed cues.

## 9. Current Supabase platform notes (reviewed 2026-12-05)

- Supabase announced that new public-schema tables are no longer automatically exposed through the Data API by default, with enforcement across projects from 2026-10-30. Verify Data API exposure and explicit grants rather than assuming table creation makes a table reachable.
- Supabase CLI v3 became local-first on 2026-11-04 and asks before hosted changes; inspect installed CLI help and deployment target before running commands.
- Supabase's October 2026 TLS 1.2 cipher deprecation may affect older embedded TLS stacks. Confirm ESP32 TLS library/cipher compatibility with the current hosted endpoint before field rollout; prefer supported TLS 1.2/1.3 suites and maintain OTA capability.

## 10. Completion criteria

Backend compatibility is not complete until:
- [ ] A development Supabase project is selected and its ref recorded outside public Git metadata as appropriate.
- [ ] Both migrations apply cleanly to a fresh project.
- [ ] RLS/privilege tests pass for anonymous, member, non-member, active-seat, and owner roles.
- [ ] Both Edge Functions deploy and pass endpoint tests with test secrets.
- [ ] Match RPC tests cover success, stale version, membership, seat, payload limits, and quit behavior.
- [ ] Firmware adapter maps all backend outcomes and preserves the outbox across sleep/reboot.
- [ ] Device token storage/revocation and action idempotency decisions are implemented.
- [ ] Supabase Security Advisor and logs are reviewed.
- [ ] Gemini UI/turn-cue ZIP is reviewed against the OS Integration Contract and integrated in a dedicated PR.

Until then, repository status remains **committed source / not deployed / not runtime-verified**.


## 11. References

### Supabase platform source links

- [Supabase breaking changes and Data API exposure timeline](https://supabase.com/changelog?types=breaking-change)
- [Supabase Data API changelog](https://supabase.com/changelog?tags=data+apis)
- [Supabase CLI documentation](https://supabase.com/docs/reference/cli/introduction)
- [Supabase Edge Functions documentation](https://supabase.com/docs/guides/functions)
