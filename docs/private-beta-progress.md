# Amuslate private beta register

## 2026-12-13 • Batch 1 backend complete

- Staging baseline was one profile, one device, five check-ins, zero matches, seven confirmed accounts, no site owner, and an empty games catalog. Production and the website branch are outside this work.
- Applied preview_beta_questionnaire on staging after rollback testing. Verified 24 questions, no prompt residue. Roster reservations are trusted data and must never be committed.
- Prompt cap uses UTC days and a 30 minute default interval. Only ask on safe transitions. Later defers for 24 hours. Skip closes this revision for that context. Human results identify the respondent to the owner.
- Applied preview_beta_authoritative_stack as one transaction. Adapted the 20 drafts at 3e16ece48ccccca4b2c559875830f4fb863ca531 and six preview extensions. Retained the existing owner and voluntary feedback tables. Staging-only SQL lives under supabase/beta in apply order. Never run the CI bootstrap on staging.
- Registration requires a confirmed reserved account. Reserved four numbered labels, owner and bot outside Git. Lookup uses compact labels such as BetaUser1. Beta registration generates private handles, keeps first-name preferences and limits messaging to three quick replies. Alert preference writes and client state submission are disabled.
- Staging dashboard verified after reload with signups and anonymous sign-in disabled, Email enabled. The owner has not been activated.
- Ran rollback multiplayer checks before and after migration. Retried creation and command, verified names, outsider denial, departure, durable AI job and single execution. Existing profile, paired device and five check-in checksums matched. Applied preview_beta_ai_schedule. Both 30-second jobs reported success.
- Applied preview_beta_bot_player after creating a confirmed, ordinary user without email delivery. Only explicit invitations are accepted. Tested acceptance, one move, AI label, catalog denial and feedback denial. Fixed pending-lobby labels. Applied preview_beta_csv and tested spreadsheet quoting, owner checks, multiple selection and review.
- After applying migrations, reran rollback tests. Original data checksums matched again excluding the new bot. Zero matches, reports, prompt records, human alert preferences or site owners remained. SQL tests exercise database calls with simulated JWT subjects. Real invitation links, browser sessions and cross-device persistence still require rehearsal.
- Security advisor flagged callable authenticated definer functions and leaked-password protection. No anonymous public RPC grants. Private RLS tables intentionally deny direct access. Review RPCs and password protection again before release.
- The dedicated [backend CI workflow](../.github/workflows/beta-backend.yml) rebuilds the schema on hosted-runner PostgreSQL 16 with pg_cron, fixture Auth and the pinned base migrations. [Initial suite passed](https://github.com/mhand82/AmuSlate/actions/runs/49186160121). [Three-session persistence test passed](https://github.com/mhand82/AmuSlate/actions/runs/49186236750) with a committed human move, bot reply and idempotent retry under the authenticated role.
- Staging rollback tests covered six question types, malformed answers, targeting, retirement, stale edits, owner-only editing, recovery consent, stale recovery versions, a check-in replay after opt-out and conflicting check-in retries. No live console credentials were used. CI fixtures in supabase/beta/ci are for disposable databases only.
- Backend completion excludes browser integration and invitation redemption, which are Batch 2 and 3 gates. Public signups and anonymous sign-ins remain disabled as verified in the staging dashboard.
- Batch 2 and Batch 3 pending. Audit artifact 16705200775 was retrieved by the GitHub connector for successful run 49182672651. Evidence still needs inspection. No release approval.

## Execution notes

Apply numbered files individually as atomic migrations on the matching staging baseline only. File 02 must run in a single transaction including final privilege assertions. For 04, first reserve the bot as number -1 and create its matching confirmed Auth account through trusted administration. Human addresses stay in private.beta_roster. Insert additional reservations without a number to allocate from 5 onward. Site ownership is a separate trusted step after activation.

Tests in supabase/beta/tests are rollback fixtures for the pre-invitation baseline, with bot enrolled, no matches, no owner, original question revisions and default frequency. Run each separately with stop-on-error. Do not run these fixtures against live testers or production.

## Next release gates

Inspect the audit ZIP contents, repair the 29-game website and four known regressions, integrate safe prompts and the owner dashboard, and verify the account build and both Cloudflare gates. Generate the owner's invitation only from a trusted environment. Verify activation and rehearse with disposable accounts before preparing any tester links. No invitations sent. Physical console and real-device haptics deferred.
