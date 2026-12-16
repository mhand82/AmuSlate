# Private beta entry

Use the [beta address](https://amuslate-beta.amuslate-preview.pages.dev/) for every invitation. See [owner instructions](../../docs/beta-account-help.md).

The invite-only build adds a Pages advanced-mode Worker. Keep Cloudflare Access on the beta hostname, route every path through the Worker and use fail-closed behavior for quota failures. Static-only hosting is unsuitable for this build. The normal offline build has no Worker.

The staging `beta-entry` function verifies the Access application JWT against the team signing keys, issuer and application audience. Supabase gateway JWT verification is disabled for this function because first-time users have no Supabase session. The function handles authentication itself. Update the issuer and audience if the Access application changes. Keep the service key in the function environment.

Apply `supabase/beta/16_beta_entry.sql` after the staging roster and delivery migrations. Only the service role may call the roster check. Registration creates a new confirmed user with the verified address. The same check binds the account on authenticated sign-in. Games require the corresponding Supabase access token in a secure HttpOnly cookie, a matching email, and an active database session. The browser uses the portal's existing refresh flow when the cookie expires.

For release, preserve the current live game catalog and use the invite-only build with the staging origin, publishable key and tables enabled. Direct uploads must include the generated `_worker.js` alongside the asset manifest. Check the deployment reports `uses_functions` and the correct branch alias before sharing. Tidebreak is a standalone module in the game library. Its private rooms use the staging migration `17_tidebreak_rooms.sql`, already applied as `20261215034345`. The original release hashes are recorded in `tidebreak.pages.json`.

Smoke test the home page and a direct game URL in a fresh browser. After Access verification, check that a new approved roster address sees password creation, that a returning tester sees sign-in, and that logging out blocks a newly loaded game. Keep recovery links available via the existing reset page.
