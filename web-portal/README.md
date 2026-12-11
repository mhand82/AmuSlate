# Amuslate website preview

Build the static site and serve it from the repository root with Node.js 24 and Python 3.

```sh
node --test web-portal/test/*.test.mjs
node web-portal/build.mjs
python3 -m http.server 8080 --bind 127.0.0.1 --directory web-portal/dist
```

The [player page](http://127.0.0.1:8080/player.html) opens the 29 local game exports, the console tour and the practice table. The practice table keeps its nine-cell board and two display names in page memory. The default build serves the local games and shows account services as offline.

## Shared matches

The [match room](http://127.0.0.1:8080/matches.html) uses the authenticated human account for profile settings, invitations, Connect Four turns, match messages and console recovery controls. The server owns the board, seats, version and outcome. Each client sends a column, expected version and action UUID. After a lost response, reconnecting replays the pending action and reads a fresh snapshot. Browser access and refresh tokens stay in this tab’s memory. If the access token expires during play, the page renews it and retries the same request. Reloading requires sign-in, and pending moves in IndexedDB are scoped to the account and match.

The site owner is assigned in the isolated database. That account can change game availability. Paired-console owners can grant or revoke recovery location consent, request one location on the next wake, mark a console lost and mark it found. Human game alert preferences default to off for each event and channel. The test database records eligible events and removes pending events on opt-out. Email and SMS delivery are offline.

## Verification

The preview build workflow runs the Node tests and uploads the static site as an Actions artifact. Its Chromium test covers Connect Four at phone width, both winners, draw, turn ownership, undo and restart.

If Chrome is installed outside your shell's search path, set `AMUSLATE_CHROME` to the full path to its executable before running the tests.

The browser and console workflow builds a separate account-enabled site and runs GoTrue, PostgREST and PostgreSQL on the runner. It applies the pinned development SQL contracts and the preview review drafts to this disposable database. The workflow also opens all 29 game pages in Chromium. The firmware integration compiles the pinned `AuthoritativeMatchClient` and identifier routines with ArduinoJson. Host files stand in for LittleFS flash. The pinned firmware transport runs over certificate-verified loopback HTTPS using libcurl. Tests reject an unrelated certificate, oversized responses and excessive JSON nesting. This exercises command serialization, durable retries and acknowledgements. The ESP32 Wi-Fi/TLS stack, physical flash, touch and panel refresh still require a console.

Account-enabled builds use `AMUSLATE_PREVIEW_AUTH_ORIGIN` and `AMUSLATE_PREVIEW_PUBLISHABLE_KEY`. CI supplies an isolated origin and a public fixture key. Public artifacts use the default offline configuration.
