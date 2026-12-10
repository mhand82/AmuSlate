# Device pairing and revocation draft

This is an isolated development protocol. Device ownership and check-in credentials are separate from the human session used for games. A paired check-in credential cannot make a move, look up a player, or approve another device.

## Pair from the console

1. A signed-in operator with `devices.provision` calls `admin_provision_device(p_hardware_uid, p_friendly_name)` on an unowned inventory record. The one-time setup key is returned once and expires after 24 hours. Transfer it to the actual console using a trusted local provisioning channel. Reprovisioning invalidates the previous key and pending attempt. An operator cannot take over an owned console.
2. The console creates a UUIDv4 attempt, an independent 16-character hexadecimal display code, a 32-byte poll secret, and a 32-byte check-in token. The two long values are lower-case hexadecimal strings. Persist the pending attempt in protected device storage before sending it.
3. Send `POST /functions/v1/device-pairing` with `action: "begin"`, `hardware_uid`, `setup_key`, `attempt_id`, and `display_code_hash`, `poll_secret_hash`, `checkin_token_hash`. Hash the UTF-8 lower-case hexadecimal strings with SHA-256 and send lower-case hexadecimal digests. Display the hardware ID and code after the endpoint confirms the pending attempt. A retry of the same attempt and exact payload returns the same receipt. The attempt lasts at most 10 minutes.
4. The signed-in device owner calls `confirm_device_pairing(p_hardware_uid, p_display_code, p_friendly_name)`. The owner enters the code from the actual console. The server assigns ownership and activates the stored check-in digest. The browser receives the device and attempt IDs and pairing state. Exact confirmation retries by the same owner return the paired receipt. An additional account cannot confirm or reuse it.
5. Poll the device endpoint with `action: "poll"`, `attempt_id` and `poll_secret`. A successful status contains the device ID and attempt ID. When paired, durably commit the device ID and locally generated check-in token. Delete the transient setup key, poll secret and display code. Use the check-in token with the existing check-in endpoint.
6. If the outcome of a request is uncertain, retain the same persisted attempt and credentials. A paired receipt remains obtainable while its token and ownership are current. After expiry, create a new attempt with fresh secrets, using a current provisioning key.

The database stores digests only. The console keeps its bearer token and the browser never handles that token. Use verified TLS. Keep setup keys, poll secrets, displayed codes, tokens and their hashes out of logs, analytics and support messaging.

## Manage ownership

Use `list_my_paired_devices` to retrieve up to 50 devices scoped to the requester. It returns hardware and display identifiers, last seen time, and consent and lost-mode flags. Use the last `device_id` as the next `p_before_device_id` cursor. The current owner can call `revoke_device_pairing(p_device_id)`. After an ambiguous revoke outcome, refresh the owner listing.

Revocation invalidates the device credential and all pending or completed pairing proofs. It removes raw check-ins and pending alerts, clears location consent and current-location metadata, and leaves the device unowned. Existing historical locations remain scoped to their original owner. Account erasure also invalidates the pairing. Re-pair through new operator provisioning. Pairing never turns on location consent.

The old `claim_device` RPC is closed by the draft. Existing paired credentials continue to work. Unused legacy claim codes require reprovisioning. The pairing Edge Function and the SQL review draft require coordinated rollout after hosted authorization, protected storage, request rate controls and physical-device validation.

## Client adapters and protected storage

The browser Device setup page at `/` uses the signed-in owner's account to confirm pairing, list consoles, and remove a link after confirmation. The operator page at `/provision/` uses a separate tab session and requires `devices.provision` at the database. It briefly shows a masked setup key that can be revealed or copied. Pairing codes and setup keys stay out of the browser game outbox and web storage.

Run `npm ci` and `npm run dev` from `web/`. Copy `web/.env.example` to `web/.env.local` with the HTTPS project origin and publishable or legacy `anon` key for an authorized development backend. The pages use an existing email and password account. `npm test` runs the adapter tests, and `npx playwright install chromium` followed by `npm run test:browser` runs the browser checks.

The ESP32 adapter uses a single protected record for the pending attempt. After a paired receipt, it atomically replaces that record with the active check-in credential and discards transient proofs. The NVS adapter requires an already encrypted flash key partition and a dedicated NVS data partition. The stock build keeps the offline entry point. The review build's **Console setup** menu displays the hardware ID and requires an explicit touch action before accepting setup input over USB. It shows the pairing code only after checking the pending receipt. After a restart, it can check and retry the saved attempt. **Verify link** sends a credential-backed heartbeat without location. If the server declines that credential, clearing the local link requires a separate confirmation.

## Administrative recovery

Use `admin_list_unpaired_devices` with `devices.provision` to review inventory with no owner. The distinct `devices.recover` scope can request or cancel recovery for a known device, subject to current owner consent. Owners keep exclusive access to their location history through the application. Recovery operators cannot enable consent or unpair someone else's console. The isolated test exercises the actual pairing and check-in Edge handlers against PostgREST with separate operator, owner and device proofs.

The console adapter can send an explicit heartbeat with the paired token. It sends device identity, trusted UTC time and optional battery percentage. The response gives a scan authorization flag and request version after validating the server response. Failures clear that local authorization. The heartbeat has no scanner and can run without location consent.

### 4 MiB partition review

The factory-provisioning candidate at `firmware/partitions/pairing-review.csv` preserves the stock Arduino system NVS, dual OTA slots, OTA metadata, and LittleFS offsets and capacities. It reserves 12 KiB for `pairing_nvs` and 4 KiB for flash-encrypted `pairing_keys` by reducing the coredump reservation from 64 KiB to 48 KiB. The default firmware build still uses its stock layout. The candidate targets new units and requires separate approval for key provisioning and physical validation. It is unsuitable for an in-place partition update over OTA.

For a compile-only review, run `pio run -d firmware -e amuslate_pairing_review`. Copy `firmware/include/pairing_config.h.example` to the ignored `pairing_config.h` for development project values, including its TLS trust anchor and a time server. Keep Wi-Fi credentials and setup keys out of that header. The firmware CI build exercises the configured application with synthetic project values.

On an authorized, prepared review unit, use `python firmware/tools/send_pairing_setup.py <serial-port>` in a terminal with `pyserial` available. The tool hides the passphrase and setup key during entry and waits for the console's USB prompt before sending one packet. For a saved attempt or verification, enter the Wi-Fi details and leave the setup key blank. Wi-Fi credentials remain in RAM for the active setup session. The pairing screen requires a prepared encryption key partition and verified physical touch, NVS power-loss, and TLS behavior before release. The touch and battery assignments in `firmware/include/pins.h` differ from `AGENTS.md` and need to be checked against the target board.
