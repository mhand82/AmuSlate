# Amuslate private beta register

## 2026-12-13 • Batch 1 in progress

- Staging baseline was one profile, one device, five check-ins, zero matches, seven confirmed accounts, no site owner, and an empty games catalog. Production and the website branch are outside this work.
- Applied preview_beta_questionnaire on staging after rollback testing. Verified 24 questions, no prompt residue. Roster reservations are trusted data and must never be committed.
- Prompt cap uses UTC days and a 30 minute default interval. Only ask on safe transitions. Later defers for 24 hours. Skip closes this revision for that context. Human results identify the respondent to the owner.
- Applied preview_beta_authoritative_stack as one transaction. Adapted the 20 drafts at 3e16ece48ccccca4b2c559875830f4fb863ca531 and six preview extensions. Retained the existing owner and voluntary feedback tables. Staging-only SQL lives under supabase/beta in apply order. Never run the CI bootstrap on staging.
- Registration requires a confirmed reserved account. Reserved four numbered labels, owner and bot outside Git. Lookup uses compact labels such as BetaUser1. Beta registration generates private handles, keeps first-name preferences and limits messaging to three quick replies. Alert preference writes and client state submission are disabled.
- Staging dashboard verified after reload with signups and anonymous sign-in disabled, Email enabled. The owner has not been activated.
- Ran rollback multiplayer checks before and after migration. Retried creation and command, verified names, outsider denial, departure, durable AI job and single execution. Existing profile, paired device and five check-in checksums matched. Applied preview_beta_ai_schedule. Dedicated bot and scheduler verification pending.
- GitHub returned no workflows for 9d4985e. No CI pass inferred.
- Batch 2 and Batch 3 pending. Audit artifact 16705200775 exists for run 49182672651. Evidence still needs inspection. No release approval.
