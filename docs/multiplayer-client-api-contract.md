# Multiplayer client API contract
Status: development release candidate; individual SQL components passed PostgreSQL CI run 47635002935. Hosted integration not validated.
Canonical RPC: submit_move(p_match_id uuid, p_action_id uuid, p_expected_version integer, p_public_state jsonb, p_next_active_seat integer, p_private_state jsonb default null).
Authenticated human session required; device check-in token is not sufficient. Browser and console use same contract. Persist action UUID and exact payload before transmission; retry unchanged after ambiguous transport failure. Response contains match_id, action_id, version, active_seat, updated_at. Never overwrite newer local state with an older acknowledgement. On 40001 fetch authorized current state and reconcile; do not blindly replay changed payload. 42501 means access denied or turn unauthorized; 22023 means invalid payload or reused ID with different payload. Public/private state limits are 16384/8192 bytes measured by pg_column_size, not wire length.
Legacy five-argument submit_move execution revoked for public, anon, authenticated by release candidate. Six-argument submit_move_idempotent remains transitional alias.
No client credentials or service keys committed. Browser admin uses authenticated role and explicit authorization; no privileged bypass of player move rules.
Open gates: firmware UUID representation and durable outbox mapping, browser session integration, simultaneous requests, receipt retention and private payload minimization, account deletion, AI progression, server game rules, secure device delegation. Do not deploy until migration and hosted authorization review.

## Authoritative Connect Four v1 (provisional, private runtime)

Browser and firmware use the same proposed command shape. Start, self-quit, and creator cancellation take a match UUID, a durable action UUID, and the expected match version. A move also takes a command object with exactly one integer `column` from 0 through 6. The server derives the acting seat from the authenticated human account. The legacy client-state submit RPC cannot modify a pinned match.

An action acknowledgement reports the version at which that action committed. Store the action UUID and exact payload before transmission. On an ambiguous failure, retry the same UUID and payload. On a stale version (40001), fetch authorized current state and decide whether a new action is still appropriate. Ignore older snapshots and acknowledgements when advancing local state. A creator who voluntarily quits can retrieve their exact quit receipt and loses current match access and cancellation authority.

AI runs asynchronously. A human move or quit can be followed by another version before the original acknowledgement arrives. Refresh or subscribe to authorized snapshots and render the seat at the latest version. Treat a null active seat as terminal, and distinguish a cancelled board from a natural win or draw using match status and outcome. Clients never supply AI commands, start or retry AI jobs, or read AI acknowledgements.

Public authoritative endpoints stay disabled pending an end-to-end audit of exposed match reads and legacy mutation paths, account deletion and receipt retention, least-privilege worker integration, hosted authorization tests, and browser and firmware session validation.

Account deletion removes the deleted user's receipts and match access, including replay of a former quit acknowledgement. Remaining players may see an asynchronous version advance, AI substitution or terminal cancellation. A historical completed result can reference an empty seat after its account is removed. See the [account erasure draft](account-erasure-contract.md) for retry behavior and retained data.
