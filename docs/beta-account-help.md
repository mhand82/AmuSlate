# Round 1 account help

## New tester invitations

On the owner’s Windows computer, open Generate-Invites.cmd. Enter a tester number (1 through 4) or ALL for all four. The tool uses the private local roster. Each new tester invitation expires 48 hours after generation. Generating a replacement invalidates the previous unused invitation. Give each person only their own link in the invitation template. No email is sent automatically.

If activation was interrupted, have the tester try signing in with the password they chose. If the account exists, use the password reset procedure. Only issue a replacement invitation for an unactivated account.

## Forgot password

1. The tester opens My account, selects **Forgot password?**, enters their invited email and selects **Request reset**. Requests for a confirmed tester account appear in the owner dashboard under **Password resets**. Repeated requests share a single entry.
2. Open Generate-Invites.cmd. For Beta User 1 enter **R1**, for Beta User 2 enter **R2**, and so on. Check that the number and address in the trusted tool match the dashboard before proceeding. Enter the staging service role key only in the masked local prompt.
3. Send the generated reset link privately to the registered email shown in the trusted tool. Never forward a link to a different address or share the generator window. Reset links use Supabase’s existing short expiry. Ask the tester to open Amuslate, complete the Cloudflare email PIN if needed, then open the link in that same browser profile and choose a new password.
4. Select **Close request** once the link is sent. This clears the queue entry. It does not cancel the link. If a link expires, repeat the reset process.

For the owner's own account run `./Owner-Invite.ps1 -ResetPassword` locally in PowerShell. The tester queue excludes the owner and bot. Keep both the service role key and all personal links private.
