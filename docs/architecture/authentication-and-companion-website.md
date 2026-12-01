# Authentication Architecture and Companion Website Planning

> **Status:** Planning reference only. No account creation, website login, or authentication implementation is being introduced by this document.
>
> **Repository:** `mhand82/AmuSlate`
>
> **Purpose:** Preserve the current authentication-related code findings and provide portable context for future ChatGPT, Gemini, Codex, or other AI assistants that can read this GitHub repository.

## 1. Executive summary

The current firmware contains a small direct-HTTP client for Supabase REST and RPC endpoints. It authenticates requests with a configured Supabase **anon/public API key** in both the `apikey` header and a `Bearer` authorization header. It also sends a device identifier as application data to associate requests with a player record.

This is **not yet a user account or login system**:

- No Supabase Auth sign-up, sign-in, password reset, OAuth, or logout flow was found in the inspected firmware.
- No Supabase Auth access-token or refresh-token lifecycle was found.
- The device identifier is a claimed identifier supplied by the firmware; the reviewed code does not prove device ownership cryptographically.
- The repository snapshot does not contain SQL migrations, RLS policies, or the implementation of the `submit_turn` RPC, so server-side authorization cannot be confirmed.
- The Supabase client implementation exists, but the inspected `firmware/src/main.cpp` does not instantiate or call it.
- No companion website account/login implementation or selected website framework was identified in the reviewed files.

The existing code is best described as an **early Supabase connectivity/data-access layer for device multiplayer**, not a completed authentication architecture.

## 2. Verified current state

These observations were made from the source files linked below. Re-check the code before relying on them for a future implementation.

### 2.1 Main components

| Component | Responsibility in current code |
|---|---|
| `AmuslateSupabaseClient` | Firmware-side wrapper around selected Supabase REST/RPC operations. |
| `sendRestRequest` | Shared HTTP request helper; checks Wi-Fi, configures HTTPS client, adds headers, sends request, and returns response data. |
| `WiFiClientSecure` | Secure-client transport object used by the request helper. |
| `HTTPClient` | Sends HTTP methods to Supabase endpoints. |
| ArduinoJson | Serializes request bodies and parses JSON responses. |
| `secrets.h` (local, ignored) | Intended local configuration source for Wi-Fi and Supabase settings. |
| Supabase REST API | Used for `players` and `rooms` table operations. |
| Supabase RPC endpoint | Used for the `submit_turn` database function call. |

Key source files:
- [Client interface](../../firmware/src/network/supabase_client.h)
- [Client implementation](../../firmware/src/network/supabase_client.cpp)
- [Secrets template](../../firmware/include/secrets.h.example)
- [Ignore rules](../../.gitignore)
- [Firmware entry point](../../firmware/src/main.cpp)
- [PlatformIO configuration](../../firmware/platformio.ini)

### 2.2 Request authentication headers

The shared request helper adds these headers to requests:

- `apikey: <configured anon key>`
- `Authorization: Bearer <configured anon key>`
- `Content-Type: application/json`
- `Prefer: return=representation`

Important distinction: in this code, the Bearer value is the same configured Supabase anon/public key. It is **not** a user-specific access token obtained from Supabase Auth. The code reviewed does not create, store, refresh, or revoke user sessions.

A Supabase anon key is a project-level client key and should be treated as public when used in client applications. It is not a substitute for user identity or database authorization. Never place a Supabase service-role key in device firmware or browser code.

### 2.3 Current request flow

```mermaid
sequenceDiagram
    participant FW as ESP32 firmware
    participant Client as AmuslateSupabaseClient
    participant Helper as sendRestRequest
    participant SB as Supabase REST / RPC
    FW->>Client: Call player / room operation
    Client->>Helper: Method, endpoint, JSON body
    Helper->>Helper: Check Wi-Fi connection
    Helper->>Helper: Add apikey and Bearer anon-key headers
    Helper->>SB: HTTPS request
    SB-->>Helper: HTTP status and JSON response
    Helper-->>Client: Response body / error
    Client-->>FW: Parsed player, room, or turn result
```

This diagram describes the client code's intended request path. It does not establish that the current firmware application invokes this path at runtime.

### 2.4 Operations implemented by the client wrapper

| Method | Endpoint / behavior | Data association |
|---|---|---|
| `registerPlayer` | POST `/rest/v1/players?on_conflict=device_id`; intended as an upsert keyed by `device_id`. | Sends device ID, display name, and last-seen timestamp; parses the returned player UUID. |
| `createRoom` | POST `/rest/v1/rooms`. | Creates a room with game, status, host player, current-turn player, turn number, board state, and room config. Generates a six-character room code. |
| `joinRoom` | PATCH `/rest/v1/rooms?room_code=eq.<code>&status=eq.waiting`. | Attempts to set the guest player and move the room to active; checks whether a row was returned. |
| `fetchRoom` | GET `/rest/v1/rooms?room_code=eq.<code>&select=*&limit=1`. | Reads a room by room code and parses its state. |
| `submitTurn` | POST `/rest/v1/rpc/submit_turn`. | Sends room code, device ID, expected turn, move payload, next board state, game-over flag, and optional winner device ID. Parses success, turn number, and status. |

The RPC call suggests an intended server-side turn operation, but its actual transaction logic and authorization rules are not present in this repository snapshot.

### 2.5 Credential and identifier inventory

| Value | Current role | What it does not prove |
|---|---|---|
| Wi-Fi SSID/password | Connects the ESP32 to a network. | Does not identify a user to AmuSlate. |
| Supabase project URL | Identifies the Supabase project endpoint. | Is not a credential. |
| Supabase anon/public key | Project-level API key sent in request headers. | Does not identify a particular person or device. |
| Device ID | Client-supplied identifier used to associate player and turn activity. | By itself, does not prove the caller owns a registered device. |
| Player UUID | Database row identifier returned after player registration. | Is not, by itself, an authentication token. |
| Room code | Short code used to locate/join a room. | Is not a user login credential and should not be treated as strong authorization. |

### 2.6 Secret storage observations

The example configuration instructs developers to create a local `secrets.h`. The repository's ignore rules include `firmware/include/secrets.h`, `**/secrets.h`, and common `.env` patterns.

**Important repository hygiene note:** the tracked `firmware/include/secrets.h.example` observed during review contained literal-looking Wi-Fi SSID/password values rather than obvious placeholders. This planning note intentionally does not reproduce them. Confirm whether they are real; if they are, rotate the Wi-Fi password and replace the example values with unmistakable placeholders. A tracked example file must never contain live credentials.

The Supabase anon key is expected to be public in a client application, but its exposure is safe only when database permissions and RLS policies are correctly configured.

## 3. Security and implementation gaps

The following are grounded in the inspected repository, not assumptions about the live Supabase project.

### 3.1 TLS certificate verification is disabled

The request helper calls `WiFiClientSecure::setInsecure()`. This disables server certificate verification. HTTPS encryption without certificate validation does not reliably protect the device from an active man-in-the-middle attack.

**Before production use:** configure certificate validation using an appropriate trusted root CA or a carefully maintained certificate-pinning strategy. Plan for certificate rotation and device firmware updates.

### 3.2 Device ID is not device authentication

The client sends `_deviceId` as data. The reviewed code does not show a device-held private key, signed challenge, per-device secret, or short-lived device token proving that the caller is the legitimate device.

A client-supplied identifier can be copied or spoofed. Do not authorize sensitive actions solely because a request includes a known device ID.

### 3.3 Backend authorization cannot be verified from this repository

The inspected `supabase/migrations/` and `supabase/functions/` directories contain only placeholder files. No SQL schema, RLS policy definitions, grants, or `submit_turn` function implementation were available to inspect.

Therefore, this repository alone does not establish:
- Whether RLS is enabled on the relevant tables.
- Which roles can read or write player and room rows.
- Whether anonymous clients can create, join, or mutate arbitrary rooms.
- Whether `submit_turn` validates room membership, current player, expected turn, and legal state transitions.
- Whether room-code access is rate-limited or protected against guessing.

These must be inspected in the actual Supabase project and added to version control as migrations before relying on them.

### 3.4 Client wrapper is not wired into the inspected application entry point

The reviewed `firmware/src/main.cpp` initializes hardware/UI behavior but does not include, instantiate, or call `AmuslateSupabaseClient`. The presence of a client implementation does not mean cloud multiplayer is active in the current boot/application flow.

### 3.5 Shared public key is not a user session

The anon key is shared by client installations. It cannot distinguish one signed-in website user from another. A future companion website must use a real identity/session mechanism and enforce authorization on the server/database.

## 4. Future companion website: recommended conceptual architecture

This is a recommendation for later planning, not a decision that has already been implemented or that a particular frontend/backend framework has been selected.

### 4.1 Separate three identities

Keep these concepts distinct:

1. **Human account** — the person who registers and signs in to the companion website.
2. **Physical device** — an AmuSlate device that has been securely claimed or paired with an account.
3. **Player profile** — the game-facing display name and player record. It may be linked to a human account, a device, or both depending on offline/guest requirements.

Avoid using a device ID as the human account identity. Avoid treating a player UUID as proof of authentication.

### 4.2 Suggested sign-up and sign-in flow

A future website flow could look like this:

```mermaid
sequenceDiagram
    actor User
    participant Web as Companion website
    participant Auth as Supabase Auth
    participant DB as Postgres with RLS
    User->>Web: Register or sign in
    Web->>Auth: Sign-up / sign-in request
    Auth-->>Web: Session (short-lived access token + refresh mechanism)
    Web->>DB: Request with user access token
    DB->>DB: Validate JWT and apply RLS policies
    DB-->>Web: Only rows the user is authorized to access
```

Recommended capabilities to plan for:
- Account registration and email verification.
- Sign-in and sign-out.
- Password reset / recovery if using passwords.
- Optional OAuth only if desired.
- Session persistence using the auth provider's supported secure mechanism.
- Account deletion and data export/retention decisions.
- Clear separation of public profile fields from private account data.

If Supabase Auth is selected, use its supported client library for the chosen website stack rather than hand-rolling password storage or JWT handling.

### 4.3 Suggested device-pairing flow

A website account should not automatically gain control of a device merely by knowing its serial number or device ID.

A safer future pairing model:
1. User signs in to the website.
2. Device enters an explicit pairing mode and displays or otherwise securely exposes a short-lived one-time pairing code.
3. Website submits that code to a trusted backend endpoint.
4. Backend validates the code, expiry, and one-time use, then binds the authenticated account to the device.
5. Device receives or obtains a device-specific credential through a secure provisioning process.
6. Backend supports revocation/unpairing and credential rotation.

The precise pairing UX and device credential mechanism need design work before implementation. A short pairing code should be rate-limited, expire quickly, and be single-use.

### 4.4 Token and credential handling principles

For a future website:
- Use the auth provider's supported sign-in flow; never store raw passwords.
- Treat access tokens as bearer credentials. Do not log them, place them in URLs, or commit them.
- Use the provider's supported refresh/session handling; do not invent a custom refresh-token protocol.
- Prefer secure, HttpOnly, SameSite cookies if the chosen web architecture uses a server-managed session. If using a browser SDK session, follow that SDK's current security guidance and assess XSS exposure.
- Never expose a service-role key to browser JavaScript, mobile apps, or firmware.
- Keep server-only secrets in deployment secret storage.
- Revoke sessions and device credentials on logout/account recovery/unpairing as appropriate.
- Apply least privilege and RLS to every user-owned table.

For the ESP32:
- Do not embed human account passwords or website refresh tokens in firmware.
- Do not assume the public anon key is a device identity.
- Use per-device credentials or a provisioning flow if the device must act independently.
- Protect stored device credentials using hardware-supported secure storage where available; assess flash extraction and physical access risks.
- Make revocation and rotation possible.

### 4.5 Database authorization model to evaluate

When backend schema work begins, evaluate tables/relationships such as:
- `profiles`: public/display profile linked to an auth user ID.
- `devices`: device registration, ownership/claim state, credential metadata, and revocation status.
- `device_pairing_codes`: hashed, short-lived, single-use pairing challenges (or equivalent server-side ephemeral mechanism).
- `players`: game-facing player state, linked to a user and/or device according to guest/offline requirements.
- `rooms` and room membership: explicit host/member relationships and game state.

These are conceptual names, not a claim that these tables exist.

RLS and trusted server-side operations should enforce:
- Users can read/update only their own private profile and owned devices.
- A device can act only as itself and only within authorized rooms.
- Room membership and current-turn authorization are checked server-side.
- Turn updates are atomic and validate expected turn/version to prevent stale or replayed moves.
- Public room discovery exposes only intentionally public fields.
- Pairing, account recovery, and device revocation are rate-limited and auditable.

Do not rely on obscurity of UUIDs or room codes as the sole access control.

## 5. Suggested implementation order when the project is ready

1. **Choose the website architecture and identity provider.** Confirm whether Supabase Auth remains the desired provider and choose the website framework/deployment model.
2. **Inspect the live Supabase project.** Export/inspect current schema, RLS, grants, functions, and API settings. Do not infer these from this repository's placeholder directories.
3. **Version the database.** Add migrations for schema, constraints, indexes, RLS policies, grants, and RPC functions.
4. **Define the identity model.** Decide how human accounts, player profiles, devices, guests, and rooms relate.
5. **Build website account flows.** Registration, verification, login, logout, recovery, session handling, and account lifecycle.
6. **Build device pairing/provisioning.** Establish device ownership with a one-time challenge and device-specific credentials.
7. **Harden firmware transport.** Replace `setInsecure()` with certificate validation; define secure credential storage and rotation.
8. **Authorize game actions server-side.** Harden room membership and turn submission, including atomic state transitions.
9. **Integrate cloud behavior into firmware lifecycle.** The current entry point does not invoke the Supabase client; define when networking starts, reconnects, sleeps, and resumes.
10. **Test abuse cases.** Include spoofed device IDs, expired/reused pairing codes, unauthorized room reads/writes, replayed turns, token theft, revocation, and offline recovery.

## 6. Open questions for the future implementation

These questions are intentionally unresolved:
- Is Supabase Auth the chosen identity provider for the companion website?
- What frontend framework and hosting platform will be used?
- Should the website support guest accounts or guest play?
- Can one account own multiple physical devices?
- Can one device be shared by multiple household members?
- Is a player profile distinct from a login account?
- Should room creation/joining be possible without a website account?
- What pairing UX can the ESP32 hardware support (screen, QR code, short code, USB, etc.)?
- What are the offline-first requirements?
- What data should be private, public, or shareable?

## 7. Source-of-truth links

Review these files before implementing changes:

| File | Why it matters |
|---|---|
| [`supabase_client.h`](../../firmware/src/network/supabase_client.h) | Client API, data structures, constructor inputs. |
| [`supabase_client.cpp`](../../firmware/src/network/supabase_client.cpp) | Request headers, TLS configuration, endpoints, payloads, response parsing. |
| [`secrets.h.example`](../../firmware/include/secrets.h.example) | Local configuration template; check for placeholder-only values. |
| [`.gitignore`](../../.gitignore) | Intended local-secret exclusions. |
| [`main.cpp`](../../firmware/src/main.cpp) | Current application startup and whether networking is integrated. |
| [`platformio.ini`](../../firmware/platformio.ini) | Firmware build dependencies/configuration. |
| [`README.md`](../../README.md) | Product and project overview. |
| [`ui-ux-guidelines.md`](../ui-ux-guidelines.md) | Product distinction between local networking and Supabase-backed online multiplayer. |
| [`hardware-specs.md`](../hardware-specs.md) | Hardware and power constraints relevant to network/session lifecycle. |

## 8. Accuracy and maintenance rules for future AI assistants

- This document is a snapshot and planning aid, not a substitute for source inspection.
- When code changes, update this note to reflect actual implementation and keep recommendations separate.
- If Supabase dashboard configuration is not checked into the repository or otherwise accessible, explicitly state that it is unverified.
- Cite exact source paths and relevant functions in explanations and pull requests.
- Never claim that login, user creation, refresh tokens, RLS, device pairing, or authorization exists until code/configuration demonstrates it.
- Never introduce secrets into examples, tests, commits, issues, or documentation.
