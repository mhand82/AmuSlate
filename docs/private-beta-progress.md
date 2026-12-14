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

## Execution notes

Apply numbered files individually as atomic migrations on the matching staging baseline only. File 02 must run in a single transaction including final privilege assertions. For 04, first reserve the bot as number -1 and create its matching confirmed Auth account through trusted administration. Human addresses stay in private.beta_roster. Insert additional reservations without a number to allocate from 5 onward. Site ownership is a separate trusted step after activation.

Tests in supabase/beta/tests are rollback fixtures for the pre-invitation baseline, with bot enrolled, no matches, no owner, original question revisions and default frequency. Run each separately with stop-on-error. Do not run these fixtures against live testers or production.

## Batch 2 · Website and administration

Source branch `preview/amuslate-beta-admin`, based on `bc6d00e`. No edits to game exports, player pages, the game display adapter or the build script. Merge with game repairs only at integration time.

- Invite-only sign-in activates the reserved identity. First login uses a private placeholder profile. Normal profile inputs remain available outside beta mode. Invitations accept beta labels and the bot requires explicit consent. Back to matches leaves the online seat intact.
- Beta Feedback is available from site navigation. Only the signed-in matches page asks automatic questions. The library records the selected game's filename in tab storage and offers the associated question on a later sign-in. This identifies a launch, not proof of completion. No prompt code runs inside a game export. Online prompts wait for return to the match list. Tokens stay in memory.
- Administration appears after a positive owner catalog check. The dashboard supports versioned questions, targeting, retirement, daily limits and intervals, results, response review, CSV downloads and tester reservations. Direct admin navigation shows a sign-in link only. Reservations do not issue accounts, send invites or change Cloudflare Access.
- Applied `preview_beta_reserve_tester` to staging. Tested denial, idempotency and numbering in rollback. Six original reservations remain and number 5 is still available. [Backend workflow passed](https://github.com/mhand82/AmuSlate/actions/runs/49187681809).
- Local offline and invite-only builds succeeded using a separate source snapshot. The latter used staging public configuration and passed a client credential scan. [Chromium checks](https://github.com/mhand82/AmuSlate/actions/runs/49187681784) used synthetic Auth and RPC responses at 390 and 1280 CSS pixels. [Expanded browser coverage](https://github.com/mhand82/AmuSlate/actions/runs/49187806320) passed for all six question formats and frequency controls. Real invitation redemption and owner sign-in remain untested.

## Batch 2 · Integrated beta

Merged the portal and game repairs into `preview/amuslate-beta` at [f960bbf](https://github.com/mhand82/AmuSlate/commit/f960bbf90cb08ca6eb1419aa31d4d721b9fe8ce6). Both parents are retained. Local checks passed for all four build tests, the invite-only staging configuration, credential scan and 29 adapted game pages.

The first shared browser run exposed missing identity and questionnaire functions in its disposable database. [af7b98b](https://github.com/mhand82/AmuSlate/commit/af7b98b7b9074633f1d09e752db5ce65c2f059f8) updated the test bootstrap and invitation test. Chromium redeemed an isolated GoTrue invitation, rejected reuse, checked the numbered identity and submitted structured and voluntary feedback. The test retained the legacy contact privacy and lost-response checks and verified owner inbox access.

- [Browser and console match contract](https://github.com/mhand82/AmuSlate/actions/runs/49189340062) passed, including the four previous game regressions.
- [Website build](https://github.com/mhand82/AmuSlate/actions/runs/49189340080), [account portal](https://github.com/mhand82/AmuSlate/actions/runs/49189340043) and [145-case visual audit](https://github.com/mhand82/AmuSlate/actions/runs/49189340055) passed on af7b98b. The audit checks opening play and navigation. See [game findings](batch2-game-defects.md) for coverage limits.
- [Backend contracts](https://github.com/mhand82/AmuSlate/actions/runs/49188890786) passed on the merge. The follow-up changed only web integration tests and did not trigger the backend workflow.

## Cloudflare preview deployment

- Published the invite-only build of aa2abcfd7452f9f5466cf3cd227373448d2327e9 to [amuslate-beta](https://amuslate-beta.amuslate-preview.pages.dev) using Pages Preview. [Individual deployment](https://618b1b19.amuslate-preview.pages.dev) 618b1b19-53c2-4638-8289-a696d632bbc6 succeeded. The root remains on 4d32f244. No production changes.
- All 51 local build inputs matched GitHub. Uploaded 49 files including revision.txt. ZIP SHA-256 33E59C74EC45A673A4D89BAB1DA6DEF5273B19D3CECB42853BFB36675ED7843C.
- Root and wildcard policies each contained only the five approved addresses. [15 anonymous HTTPS checks](https://github.com/mhand82/AmuSlate/actions/runs/49190763090) returned Cloudflare Access login redirects on all three hosts.
- Repeated the authenticated-role match test and bot test inside a staging rollback. Verified privacy, retries and AI worker execution. No test matches or accounts remained. These database checks do not verify a browser login.

## Remaining release gates

Verify the revision past the Access gate and rehearse hosted authentication and live multiplayer. Owner activation and tester invitation distribution remain separate. No invitations sent.
