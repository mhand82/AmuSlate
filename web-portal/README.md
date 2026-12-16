# Amuslate website preview

Build the static site and serve it from the repository root with Node.js 24 and Python 3.

```sh
node --test web-portal/test/*.test.mjs
node web-portal/build.mjs
python3 -m http.server 8080 --bind 127.0.0.1 --directory web-portal/dist
```

The [player page](http://127.0.0.1:8080/player.html) opens the 30 local game exports, the console tour and the practice table. The practice table keeps its nine-cell board and two display names in page memory. The default build serves the local games and shows account services as offline.

## Shared matches

The [match room](http://127.0.0.1:8080/matches.html) uses the authenticated human account for profile settings, invitations, Connect Four turns, match messages and console recovery controls. The server owns the board, seats, version and outcome. Each client sends a column, expected version and action UUID. After a lost response, reconnecting replays the pending action and reads a fresh snapshot. Private beta sessions use IndexedDB on the website origin in the current browser profile. The saved session includes the account ID, sign-in email, access and refresh tokens, and a random login ID. Passwords and privileges are never saved. Treat every script on this origin as trusted, including games. Use My account to sign out on shared devices. Tabs use Web Locks for renewal and a transaction checks the login ID before writing rotated credentials. Other builds keep credentials in page memory. Pending moves in IndexedDB remain scoped to the account and match.

The site owner is assigned in the isolated database. That account can change game availability. Paired-console owners can grant or revoke recovery location consent, request one location on the next wake, mark a console lost and mark it found. Human game alert preferences default to off for each event and channel. The test database records eligible events and removes pending events on opt-out. Email and SMS delivery are offline.

## Verification

The preview build workflow runs the Node tests and uploads the static site as an Actions artifact. Its Chromium test covers Connect Four at phone width, both winners, draw, turn ownership, undo and restart.

If Chrome is installed outside your shell's search path, set `AMUSLATE_CHROME` to the full path to its executable before running the tests.

The browser and console workflow builds a separate account-enabled site and runs GoTrue, PostgREST and PostgreSQL on the runner. It applies the pinned development SQL contracts and the preview review drafts to this disposable database. The workflow also opens all 30 game pages in Chromium. The firmware integration compiles the pinned `AuthoritativeMatchClient` and identifier routines with ArduinoJson. Host files stand in for LittleFS flash. The pinned firmware transport runs over certificate-verified loopback HTTPS using libcurl. Tests reject an unrelated certificate, oversized responses and excessive JSON nesting. This exercises command serialization, durable retries and acknowledgements. The ESP32 Wi-Fi/TLS stack, physical flash, touch and panel refresh still require a console.

Account-enabled builds use `AMUSLATE_PREVIEW_AUTH_ORIGIN` and `AMUSLATE_PREVIEW_PUBLISHABLE_KEY`. CI supplies an isolated origin and a public fixture key. Public artifacts use the default offline configuration.

## Private browser beta

Use a separate beta host and isolated account database. Protect the beta host with the tester email allowlist. In the beta account service, leave email/password sign-in enabled and disable public signup and anonymous sign-in. Apply the pinned match contracts and preview drafts in the order used by `test/integration/bootstrap.sh` **only in the isolated database**. Assign the owner through the existing trusted database operation for `private.preview_site_owner`.

Build the site with `AMUSLATE_PREVIEW_AUTH_ORIGIN` and `AMUSLATE_PREVIEW_PUBLISHABLE_KEY` for the isolated service, plus `AMUSLATE_PREVIEW_INVITE_ONLY=1`. Serve `web-portal/dist/` over HTTPS. The beta option removes the general signup button. The account service enforces the signup restriction. The default CI artifact remains an offline preview. Each build removes the previous generated dist directory and publishes a complete replacement only on success; a failed build leaves no dist artifact. Do not run concurrent builds against the same checkout.

From a trusted terminal, supply the following beta-only values through environment variables and run `node web-portal/scripts/beta-invite.mjs tester@example.com`.

- `AMUSLATE_BETA_SITE_ORIGIN` is the private site's HTTPS origin.
- `AMUSLATE_BETA_AUTH_ORIGIN` and `AMUSLATE_BETA_PUBLISHABLE_KEY` point to the same isolated account service as the build.
- `AMUSLATE_BETA_ADMIN_KEY` is the isolated service's server-side service-role credential. Keep it out of the static build and CI logs.

The script prints one private link and sends no email. Give that link only to the intended tester. Opening the link shows the password form. Submitting it consumes the one-time invitation. The tester can then sign in, set a display name and leave feedback from Online matches. Only the site owner can read the inbox. A tester's account email appears on a report only if the tester opts in to follow-up.

Before inviting the group, rehearse with two disposable accounts on iPhone Safari and Android Chrome. Verify invite and sign-in, an online Connect Four invitation and move, resuming after sign-in, and an owner-visible feedback report. Keep email/SMS game notification delivery disabled for this round.

### Mobile game haptics

Generated game pages keep the existing catalog URLs and adapt the original semantic haptic hooks at build time; the 29 original source HTML exports are not rewritten. Compatible coarse-pointer touch devices use the Vibration API, with a browser-local on/off preference shared across games and defaulting on. Desktop and unsupported browsers hide the toggle; unsupported mobile devices use a brief grayscale border instead of vibration. Browser permissions and user activation can limit vibration. No audio is added. Real Android and iPhone testing remains necessary.
