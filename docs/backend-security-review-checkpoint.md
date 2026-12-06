# Backend security review checkpoint

Baseline ESP32 CI run 47633666257 completed successfully; this is not Revision 5 validation.

Static review of the two existing migrations identified these deployment gates:
- submit_move checks match status and version before caller membership, exposing match existence/status/version through errors to authenticated nonmembers who know a match UUID. Authorize before returning match-specific errors.
- submit_move has no durable action ID or replay receipt. Version locking alone cannot recover a lost acknowledgement. Reconcile with firmware outbox contract.
- Direct INSERT grants on matches and match_players remain after UPDATE revocation. Review creation/seat assignment through bounded authorized RPCs; initial public state and status are client-controlled.
- profiles SELECT exposes stay_logged_in_default to all authenticated users; separate private preferences from public display fields.
- match_players user_id ON DELETE SET NULL conflicts with the human-seat check constraint; define account deletion/substitution transaction.
- Client-computed game state is not server-validated; document trust model and do not claim cheat prevention.
- Test AI-seat progression and creator bootstrap under RLS.
- Review device pairing, consent races, alert dispatch and Edge Function authorization separately.

Do not deploy until fixes and fresh-database role tests pass. Preserve existing migration sources and architecture; no competing schema. No live database changes made.
