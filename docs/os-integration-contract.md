# Amuslate OS Integration Contract (Provisional)

**Status:** Draft for cross-workstream integration  
**Applies to:** ESP32 firmware, game engines, active-view UI, turn cues, local persistence, ESP-NOW, and Supabase sync  
**Last reviewed:** 2026-12-05

> This contract is intentionally provisional until the active-view and turn-cue work is delivered as a ZIP and reviewed. It defines boundaries and invariants, not a demand to rename or rewrite Gemini's implementation. Treat identifiers and example payloads as proposed adapters until the integration review is complete.

## 1. Goals and non-goals

The contract lets independently developed UI, game-engine, device, and backend work integrate without making the display layer authoritative for game rules or network state.

Goals:
- Preserve offline-first play and safe deep-sleep resume.
- Keep rendering, game rules, persistence, transport, and cloud authorization separate.
- Make turn changes and cue delivery deterministic and deduplicable.
- Support local play, ESP-NOW peers, and asynchronous Supabase matches through one game/session model.
- Bound memory, payload sizes, radio time, display refreshes, and wake duration.

Non-goals:
- This document does not prescribe the final screen design or exact active-view names.
- It does not define game-specific rules, AI behavior, or a generic legal-move algorithm.
- It does not make the ESP32 a trusted authority for account, ownership, or match membership.

## 2. System boundaries

| Layer | Owns | Must not own |
|---|---|---|
| View/UI | View routing, layout, touch interpretation, rendering, display refresh policy | Rules validation, server authorization, durable state authority |
| Game engine | Legal action validation, deterministic state transitions, turn progression, game-over rules | Display drawing, credentials, network transport |
| Session coordinator | Current session, player/seat mapping, engine/UI orchestration, event ordering | Device secrets or privileged database access |
| Persistence | Versioned checkpoints, pending action outbox, recovery | Deciding whether a move is legal |
| Transport | ESP-NOW packets and Supabase request/response adaptation | Mutating game state without engine validation |
| Backend | Identity, membership, canonical cloud version, access control, durable multiplayer state | UI-specific view routing or haptic policy |
| Cue adapter | Translate semantic events to visual/haptic cues | Inferring turns from pixels or replaying cues on restore |

A UI view may request an action. Only the game engine may accept it locally. For a cloud match, the backend must also accept the version-locked write before the client treats the cloud version as committed.

## 3. Proposed shared vocabulary

Names below are examples. Keep existing Gemini identifiers if they are already stable; write a thin adapter instead of renaming an entire UI implementation.

### 3.1 View identity

The UI should expose a stable semantic view identifier (enum/string), separate from display labels and file names. Candidate values:

- `home`
- `game_setup`
- `active_game`
- `game_menu`
- `move_history`
- `settings`
- `match_result`

The final list is owned by the UI workstream. Persist only a validated navigation hint; never persist a pointer, widget object, or transient animation state.

### 3.2 Session state

A session coordinator should expose a snapshot equivalent to:

```ts
type SessionMode = "local" | "esp_now" | "supabase_async";
type SessionPhase =
  | "setup" | "active" | "paused" | "finished" | "abandoned" | "recovery";

interface SessionSnapshot {
  schemaVersion: number;
  sessionId: string;          // stable local UUID
  gameId: string;             // stable catalog identifier
  mode: SessionMode;
  phase: SessionPhase;
  localPlayerId?: string;     // local identity, not an authorization claim
  localSeat: number;
  matchId?: string;           // Supabase match UUID when applicable
  stateVersion: number;       // monotonic engine/cloud version
  publicState: object;        // game-defined, bounded JSON-compatible state
  localPrivateState?: object; // only this device/user's private state
  turn: TurnSnapshot;
}
```

- Public state must contain no account secrets or another player's private state.
- Private state must be stored and fetched under the relevant player identity; do not put it in a broadcast packet.
- `sessionId` is a device/local concept; `matchId` is the backend match identity. Do not conflate them.
- `stateVersion` is monotonic within the authoritative session. A UI redraw does not increment it.

### 3.3 Turn state

```ts
interface TurnSnapshot {
  turnNumber: number;
  activeSeat: number;
  phase: "awaiting_action" | "action_pending" | "resolving" | "complete";
  deadlineAt?: string;        // optional UTC ISO-8601 deadline
  pendingActionId?: string;   // durable idempotency key
}
```

The engine owns turn progression. The UI displays the snapshot; it must not calculate whose turn it is from navigation state or local wall-clock assumptions. For asynchronous play, a local pending action is not equivalent to a server-accepted turn transition.

### 3.4 Semantic event envelope

Emit semantic events at state-transition boundaries. The UI/cue adapter consumes them; it should not infer them by comparing rendered frames.

```ts
interface GameEvent {
  eventId: string;            // unique, stable across retries/replay
  eventType: string;          // e.g. "move.accepted", "turn.started"
  sessionId: string;
  matchId?: string;
  stateVersion: number;
  sequence: number;            // monotonic within this event stream
  origin: "local" | "esp_now" | "server" | "restore";
  occurredAt?: string;         // UTC ISO-8601; informational only
  payload?: object;
}
```

Minimum semantic event families:
- `move.requested`, `move.rejected`, `move.accepted`
- `turn.started`, `turn.completed`
- `match.sync_pending`, `match.sync_accepted`, `match.sync_conflict`
- `match.finished`, `match.abandoned`
- `session.restored`, `session.recovery_required`

The event names may be adapted to existing code. Preserve the semantics, stable event identity, and version relationship.

## 4. Event and action lifecycle

Recommended sequence for a player action:

1. UI emits an intent with an action ID and the state version it was based on.
2. Session coordinator asks the game engine to validate and apply the action.
3. Engine returns either a rejection or a new local state plus semantic events.
4. Persistence writes the new checkpoint and, for networked sessions, a durable outbound action record before transmission.
5. UI renders the accepted local state and consumes cue events once.
6. Transport sends the pending action using the same idempotency identity on retries.
7. Backend accepts or rejects the expected version. Client records the acknowledgement and reconciles.
8. The next checkpoint records the accepted version and sync cursor before sleep.

A rejected or stale network action must not overwrite a newer canonical state. Reload the latest state, ask the engine to reconcile/replay if supported, and present a recoverable conflict rather than blindly retrying stale content.

## 5. Cue contract (visual + haptic only)

Amuslate has no speaker/buzzer. Cues must work on a four-level grayscale E-Ink display and DRV2605L haptics.

- Map semantic events to cue policy in one adapter; game rules should not call display or haptic driver functions directly.
- Keep the established haptic IDs from `firmware/include/ui_config.h` as the initial hardware mapping: tap 1, move confirmation 14, invalid move 47, turn notification 10, game over 52. Confirm these against the delivered firmware before changing them.
- A cue has a stable `eventId`, priority, and optional expiry/delivery state. Persist or checkpoint the last-consumed sequence/event ID as appropriate.
- Deduplicate by event ID/sequence. A retry, duplicate ESP-NOW packet, cloud refresh, or wake restore must not replay an old turn cue.
- A `restore` event should normally refresh the screen silently. Only a genuinely new semantic event should trigger a new cue.
- Avoid continuous animation and unnecessary full E-Ink refreshes. Respect the existing refresh/ghosting policy and minimum touch target guidance.

## 6. Persistence and deep-sleep checkpoint

Use the existing three-tier model in `docs/architecture.md`:

| Tier | Role | Suggested content |
|---|---|---|
| RTC memory | Fast, volatile resume hint | Session/match IDs, compact turn/version, wake reason, checksum |
| LittleFS | Canonical durable local checkpoint | Full bounded session snapshot, schema version, pending action outbox, sync cursor, cue-consumption cursor, integrity check |
| Optional microSD | Archive/content expansion | History, optional assets, exports; never required for core play |

Checkpoint requirements:
- Include a checkpoint schema version and integrity check (CRC/hash).
- Use atomic replacement; retain the previous known-good record until the new record validates.
- Restore only compatible schemas; provide a migration or safe recovery path for older versions.
- Never store Supabase secret/service-role keys or other server credentials.
- Store device bearer tokens only using the strongest supported hardware-backed/flash protection available; never log them.
- Do not persist raw UI pointers, touch coordinates as game state, transient animations, or derived screen pixels as authoritative state.
- Write the pending action to durable storage before network transmission; remove it only after an authoritative acknowledgement or explicit conflict resolution.

A proposed durable checkpoint envelope:

```json
{
  "schema_version": 1,
  "session": { "session_id": "...", "game_id": "...", "mode": "supabase_async" },
  "match": { "match_id": "...", "state_version": 12 },
  "turn": { "turn_number": 7, "active_seat": 1, "phase": "awaiting_action" },
  "game_state": { "public": {}, "local_private": {} },
  "navigation": { "view_id": "active_game" },
  "sync": { "acknowledged_version": 12, "pending_action_ids": [] },
  "cues": { "last_consumed_sequence": 42 },
  "integrity": { "algorithm": "crc32", "value": "..." }
}
```

This is illustrative, not a required serialized layout. Bound payload size to device memory/storage constraints and to the backend's current RPC limits.

## 7. Multiplayer transport rules

### ESP-NOW

- Treat packets as untrusted and potentially duplicated, delayed, reordered, or lost.
- Include protocol version, match/session identity, sender/seat identity, message type, sequence/action ID, expected state version, and integrity/authentication material appropriate to the threat model.
- Reject stale/replayed packets and never allow a packet's claimed seat to establish authorization.
- Keep packet size within ESP-NOW limits; fragment only with explicit bounded reassembly and timeout rules.
- Define one authoritative coordinator per match/session. The final ownership/election model remains an implementation decision to verify.

### Supabase asynchronous multiplayer

The current SQL contract uses `public.submit_move(p_match_id uuid, p_expected_version integer, p_public_state jsonb, p_next_active_seat integer, p_private_state jsonb default null)` and `public.quit_match(p_match_id uuid, p_mode text default 'self')`.

- `submit_move` is authenticated, version-locked, checks that the caller owns the active seat, updates public state and increments version, and optionally writes the caller's private state.
- A stale expected version raises SQLSTATE `40001` with `stale_match_version`; reload and reconcile, do not retry the stale payload unchanged.
- Direct client UPDATE on `matches` and `match_players` is revoked. Use the RPC boundary.
- The current `submit_move` RPC stores a client-supplied next public state; it does not run each game's rules engine. The game engine must validate moves before calling it. A future server-authoritative rules service would be a separate backend enhancement.
- Do not assume this RPC is suitable for ESP32 unauthenticated device-token access. The current grant is for `authenticated`; device-token endpoints need a separately designed trusted server-side flow if required.

## 8. Backend payload compatibility

Current SQL enforces:
- `submit_move` public state must be a JSON object and at most 16 KiB as measured by Postgres `pg_column_size`.
- Optional private state must be a JSON object and at most 8 KiB.
- `p_expected_version` is required.
- `p_next_active_seat` must identify an active seat.
- Only the authenticated active-seat player may submit a move.
- The match must be active.

Therefore:
- Keep public/private state JSON object-shaped and bounded.
- Keep device-only view/navigation/cue metadata out of cloud game state unless it is intentionally part of shared game semantics.
- Keep private per-player data out of `public_state`.
- Treat the backend's returned version/active seat as authoritative for cloud sync acknowledgement.

## 9. Error and recovery semantics

At minimum distinguish:
- Invalid local action: show invalid-move feedback; do not change state/version.
- Storage failure: do not acknowledge the action as safely persisted; remain awake or enter a controlled recovery path.
- No network: keep the durable outbox and continue offline where game mode permits.
- Duplicate action/event: idempotently acknowledge or ignore; do not duplicate moves/cues.
- Stale cloud version: fetch latest, reconcile, and require engine-supported replay or user choice.
- Auth/membership failure: stop cloud submission; do not expose private state.
- Corrupt/incompatible checkpoint: fall back to previous valid checkpoint or safe home/recovery screen.

## 10. Integration acceptance checklist

- [ ] UI exposes stable semantic view identity and an action-intent boundary.
- [ ] UI renders engine snapshots; it does not mutate canonical game state itself.
- [ ] Game engine validates every move and owns turn progression.
- [ ] Cue adapter consumes semantic events once and is silent on restore/replay.
- [ ] RTC fast-resume data is validated against LittleFS checkpoint version/checksum.
- [ ] LittleFS writes are atomic and preserve a known-good checkpoint.
- [ ] Network actions are durably queued before send and deduplicated on retry.
- [ ] ESP-NOW protocol handles replay, loss, duplicate, and stale sequence/version.
- [ ] Supabase client uses the version-locked RPC and handles SQLSTATE 40001.
- [ ] Public/private state boundaries match player visibility.
- [ ] Offline play survives failed Wi-Fi/Supabase sync.
- [ ] E-Ink refresh and haptic policies meet hardware constraints.
- [ ] No server secret or service-role key exists in firmware or client artifacts.

## 11. Verification matrix

| Scenario | Expected result |
|---|---|
| Local valid move | Engine accepts; checkpoint durable; one move cue |
| Local invalid move | No state/version change; invalid cue once |
| Wake during active match | Restore valid checkpoint; no replayed turn cue |
| Duplicate ESP-NOW action | No duplicate state transition or cue |
| Delayed/stale ESP-NOW packet | Rejected or reconciled by sequence/version policy |
| Supabase move accepted | Record returned version/seat and clear acknowledged outbox item |
| Supabase stale version | Fetch latest and reconcile; never blind-retry stale payload |
| Network unavailable | Local play continues; pending action survives sleep/reboot |
| Storage write fails | Do not mark action durably committed |
| Game ends | One terminal transition and one game-over cue |
| Tracking opt-out/lost-device directive | No location scan behavior or UI cue may override backend opt-out |

## 12. Pending review when Gemini ZIP arrives

Review and update this document against the actual implementation:
1. Map actual view identifiers, route transitions, action callbacks, and view ownership.
2. Map actual game/session/turn structures and identify duplicated state.
3. Map turn-cue event sources and verify event deduplication / wake behavior.
4. Compare haptic IDs, display refresh behavior, and touch handling with firmware.
5. Add adapters or adjust this contract only where code requires it; avoid broad rewrites.
6. Confirm payload sizes and private/public state placement against SQL.
7. Add build/test commands and a concrete end-to-end test report.

Until that review, this is an integration proposal, not proof that the UI/firmware currently implement these interfaces.
