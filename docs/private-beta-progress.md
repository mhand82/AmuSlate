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

## Cloudflare preview deployment and hosted rehearsal

- [Beta alias](https://amuslate-beta.amuslate-preview.pages.dev) and [individual deployment](https://064369e8.amuslate-preview.pages.dev) served revision aa2abcfd7452f9f5466cf3cd227373448d2327e9 after Cloudflare sign-in. Deployment 064369e8-b7c4-4ffb-8763-42b4e42b4a8b is in Pages Preview. The project root remains on its previous build. No production database or Git main changes.
- The first upload 618b1b19 had an outdated local layout with an exposed administration link. No owner data was accessible through that link. Superseded it on the preview alias before account testing. Compared all 51 on-disk inputs with the GitHub sources, allowing line-ending and trailing whitespace differences. Checked the navigation in all five archived pages. Verified ZIP SHA-256 5F64BF269FF93D98B33FAF337EF8B6A0FC7F169B419B93CA8788CB6BC2A1A09A.
- Confirmed exact allowlist matches for the root and wildcard. [15 anonymous HTTPS checks](https://github.com/mhand82/AmuSlate/actions/runs/49191453214) returned login redirects on the root, alias and corrected deployment. No unapproved third-party address was used.
- Tested two temporary confirmed Auth users with separate Chrome tabs in a single approved Access session. Before reservation, the portal denied the first account. Both users then activated temporary numbered identities. A tester opening the admin section was denied. An invitation, acceptance, two turns, sign-out, sign-in, resume and a seven-move win worked on the hosted site. Both players saw matching results. Postgame feedback appeared back in the list. The AI bot accepted an explicit invitation, responded to column four and the watcher restored the human turn. Cancelled the bot test.
- The portal cleared local state on a rejected enrollment, but one Auth session remained for the first disposable user after normal sign-outs. Revoked the remaining session in cleanup. Consider explicitly ending Auth sessions on enrollment failure. A valid Auth session alone did not grant roster access.
- Removed both temporary accounts, reservations, prompts and matches. Original profile, device and five check-in checksums matched. Eight Auth accounts including the bot, six reservations, 24 questions, zero prompts, zero matches and zero site owners remained.

## 2026-12-13 • Chess and sign-out repair

The previous upload missed seven shared files, including Chess rules. Restored them from the preview branch and verified all seven in the 56-file archive. The build now rejects missing game scripts and styles. A test copy without chess-rules.js failed as intended.

Deployed cfb355a to preview 19b62ed9. Chrome on the beta alias showed the correct revision. Start Match worked, White played e4 and the computer answered g6. Chromium coverage includes two-player moves at 390px and computer play at 1280px.

The header offers Sign out of beta and warns about organization-wide Access logout. Verified cancellation on the hosted library and tested acceptance with a simulated logout endpoint. Rejected enrollment now attempts to revoke the newly issued session. No owner activation or invitation.

## 2026-12-13 • Member navigation

Preview c3ca4e63 serves ad6b610. Verified the library link opens My account at /matches#account in Chrome. Account and match views share the current page session. The private account view shows the authenticated email, beta name, account type and console settings. Only verified owners see Admin and Open admin dashboard. Chromium tests at 390px and 1280px used synthetic users to check both roles, direct access denial and logout cleanup. Live owner activation remains pending.

## Eight-character password minimum

The staging email provider and shared invitation form now require at least eight characters for players and the owner. Verified the saved setting and the live form on preview 326f3278 (15dd0ba) with a synthetic invitation. Browser tests on both layouts reject seven characters before verification and accept eight with simulated Auth responses. No real invitation was redeemed.

## Game library cleanup

Preview 9305aa21 serves e818b5b. Removed the practice board, practice profile editor, jump link and practice script from the library page. All 29 games remain in the catalog. Checked the footer and started standalone Tic-Tac-Toe from page two on the protected beta. Browser tests cover the library at phone and desktop widths.

## Batch 2 closeout and owner assignment

Assigned the single verified, activated Amuslate Admin roster account to private.preview_site_owner on staging. Read-only authorization tests using authenticated database role and simulated claims confirmed catalog and feedback access for that account and denial for a non-owner. No credentials or invitation links recorded.

Preview 2abc36c7 serves 17699f7. All 29 library entries have decorative SVG artwork. The 13 matching designs from the archived Gemini OS menu cover 14 games including both Mahjong variants. The other 15 have new monochrome artwork. Verified library pagination, SVG rendering and mobile and desktop layouts. Original game exports and URLs are unchanged.

## Chess icon revision

Preview d19d406a serves 0908642. Replaced the archived Chess outline with a solid knight and verified its display on the live library. The final library uses 12 archived designs for 13 entries and 16 new designs. The owner confirmed a fresh sign-in. Staging Auth confirmed a recent sign-in and active session for the sole assigned owner. The visible browser tabs were separate from that session. All four code checks and the anonymous Access workflow passed. Batch 2 implementation and automated checks are complete.

## Batch 3 · Private release checks

- The owner confirmed Admin and Open admin dashboard in a fresh Incognito session. Verified the assigned owner can retrieve feedback and export an identifiable comment with a rating. A second synthetic player could not change the first response or read administration or exports. Rolled back the staging fixture and confirmed both temporary roster entries were gone.
- Reused the hosted two-player and bot rehearsal above, invitation redemption and replay tests, phone and desktop browser checks and the 145-case visual audit. The owner redeemed a live invitation. Physical consoles and real-device haptics remain deferred. Browser widths do not verify Safari or Android hardware.
- Enabled Cloudflare email PIN login on the preview wildcard. Rechecked the two five-email allowlists and kept the root project on Cloudflare login only. [Anonymous checks](https://github.com/mhand82/AmuSlate/actions/runs/49201688018) cover 33 protected routes plus the invitation gate email input. This did not send a PIN.
- Matched the four unclaimed addresses to the supplied roster. The owner requested fresh links tomorrow due to the one-hour lifetime. The Windows-only launcher uses the existing invitation script and a local encrypted roster. Its dry run checked all four entries and verified public registration remains disabled. No real tester link was generated or sent.

## Batch 3 · Website-only changes

- **Game library scrolling — implemented and tested.** Preview fa9ddf25 serves db21f54. All games shows the full 29-game catalog grouped under Grid & strategy (9), Cards, tiles & dice (15) and Daily puzzles (5). Each filter shows every matching entry. Favorites keeps the same headings and hides empty groups. The previous page index is ignored. Verified the category counts and no horizontal overflow in Chrome. Automated browser tests cover more than six favorites on phone and desktop. Console navigation, console tour and game exports are unchanged.

- **Homepage introduction — implemented and tested.** Preview 3e3bb71d serves bdaba03. Kept “Make room for play.” and updated the opening paragraph to describe friends playing across a distance on their own schedules. Verified the copy fits the live page in Chrome. Console content is unchanged.

- **Game library card — implemented and tested.** Preview 90a08e95 serves e78e907. The homepage now links to Game library with “Browse all 29 games.” Verified the link and all 29 entries in a loopback-only local preview, then verified the hosted card. The local development server is outside the deployed bundle.

- **Online matches card — implemented and tested.** Preview 8810229a serves 6147883. Verified “Play with friends and family, one turn at a time.” on both the local and hosted homepages. The destination remains matches.html.

- **Homepage headline — implemented and tested.** Preview e1e997cb serves 9e011bc. Changed the heading and page title to Game Night Everyday. Removed the website preview label, browser companion label and visible console caption. Verified the local layout and hosted headings. Console artwork remains visible.

## 2026-12-13 • Website invitations and console introduction

- Private preview a7888cb2 serves website revision 5edef47 including the shorter Round 1 checklist and invitation changes from 2b0ba37. The home cards have equal dimensions. The console caption links to About, with space for future Q&A. Sign out of beta is in My account.
- Staging migration 08 exposes other activated human beta names, supported online games and the signed-in player's match updates. The website offers Connect Four. Bot practice stays separate. No invitation was sent to a tester.
- The badge counts matches with updates. The visible signed-in website checks every 20 seconds. Notices show the latest state per match. Viewing a board clears that version in the current session.
- Tested invitations, acceptance and moves with rolled-back staging fixtures. The browser tests use simulated beta users. Remote console play awaits two consoles.

## Website navigation and match count

Preview 8c01dd3e serves fbe2271. Signed-in players can navigate Home, Game library, About, Online matches, My account, Beta Feedback and authorized Admin controls in one document. The same badge refreshes across these views, hides at zero and clears at sign-out. Reloading, opening a new tab or leaving for a standalone game ends the in-memory website session. No credentials are stored in history or browser storage. Desktop and mobile fixture tests cover navigation, a changed count, browser Back, account continuity and sign-out.

## Private beta sign-in across tabs

Preview 912ed70a serves ef07e97. This supersedes the earlier page-only sign-in. A successful beta login now persists across refresh, new tabs and local games in the same browser profile. Cloudflare Access remains independent. Sign out clears the saved Amuslate session across tabs. Sign out of beta also leaves Access. A revoked session or cleared site data requires a new sign-in. A private browser session ends when its private storage is discarded.

Desktop and mobile Chromium tests use synthetic accounts for reload, token renewal, opening a second tab, returning from Chess, and signing out with a pending refresh. No real tester credentials are used.

## Remaining release gates

Use [the invitation draft](beta-tester-invitation.md) individually. Generate the first private link when its recipient is available and confirm email PIN delivery, redemption and sign-in before distributing the remaining three. Verify the flow on actual mobile devices. The owner distributes all invitations.

## Future add-ons

- **Optional passwordless sign-in for players (deferred).** Let players request a six-digit, single-use code by email to sign in to Amuslate without a password. The Cloudflare email PIN protects the website separately. Amuslate account passwords remain required.
