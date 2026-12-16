# Round 1 account help

## New tester invitations

1. Reserve the exact email in **Admin → Testers**. Approve the same address in the Cloudflare Access policy for **Amuslate Private Beta**. Both steps are required. Remove access in Cloudflare if a reservation should no longer be used.
2. Choose **Copy beta link** and share https://amuslate-beta.amuslate-preview.pages.dev/ or use the tester’s email draft. No personal activation token is needed. Old invitation expiry times apply only to the previous token flow.
3. After email verification the tester chooses a password or signs in. If interrupted after creating the account, reload and sign in with the chosen password.
4. Refresh **Testers** to see the account status. Cloudflare approval alone never creates an Amuslate login.

## Forgot password

Cloudflare Workers Free requires each recipient to verify their address once. When ready, add each reserved address under Cloudflare Email Routing → Destination addresses and ask each tester to complete verification. This step sends a separate verification email. The Cloudflare Access PIN and beta activation do not replace it.

1. The tester selects **Forgot password?** on the sign-in screen. Amuslate automatically emails a one-time link from accounts@beta.amuslate.com to verified, confirmed testers. Each account can request a link once every five minutes, up to three times per hour. The owner dashboard lists outstanding requests under **Password resets**. Refresh after a minute. Requests clear once Cloudflare accepts the email. If an entry remains, verify the destination and have the tester request again after the cooldown, or use the manual fallback below.
2. Open Generate-Invites.cmd. For Beta User 1 enter **R1**, for Beta User 2 enter **R2**, and so on. Check that the number and address in the trusted tool match the dashboard before proceeding. Enter the staging service role key only in the masked local prompt.
3. Send the generated reset link privately to the registered email shown in the trusted tool. Never forward a link to a different address or share the generator window. Reset links use Supabase’s existing short expiry. Ask the tester to open Amuslate, complete the Cloudflare email PIN if needed, then open the link in that same browser profile and choose a new password.
4. Select **Close request** once the link is sent. This clears the queue entry. It does not cancel the link. If a link expires, repeat the reset process.

For the owner's own account run `./Owner-Invite.ps1 -ResetPassword` locally in PowerShell. The tester queue excludes the owner and bot. Keep both the service role key and all personal links private.
