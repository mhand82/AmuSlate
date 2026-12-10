# Supabase Backend Deployment

This repository contains an additive database migration and two trusted Edge Functions for Amuslate device ownership, lost-device check-ins, Wi-Fi positioning, and location alert delivery.

## Migration order

The database migration depends on the initial schema and must be applied after it:

1. `20261205000001_amuslate_initial_schema.sql`
2. `20261205000002_device_security_location_and_match_rpcs.sql`

Do not edit an already-applied migration. Use a new numbered migration for follow-up changes.

**Development branch compatibility.** The current Edge Function sources depend on the versioned consent SQL in `supabase/review-drafts/device_location_consent.sql`, which is tested in the isolated workflow. The two baseline migrations alone do not provide the generation-aware check-in arguments or the alert reauthorization RPC. Review and promote the SQL and matching Edge changes together before any approved hosted deployment.

## Device provisioning and claiming

Development pairing uses the operator-scoped, two-channel [device pairing draft](device-pairing-contract.md). Review the SQL, device-pairing Edge Function, and current console and browser protocol together. The earlier claim flow below applies only to the two baseline migrations. The newer draft closes that RPC and preserves active check-in credentials.

Each device must be provisioned by a trusted operator with a unique, one-time claim code. The signed-in owner must also have a corresponding `public.profiles` row; the original schema does not install an automatic Auth-to-profile trigger, so create that profile through the website's trusted signup flow (or the documented owner SQL bootstrap for test accounts) before claiming. Generate a random claim code of at least 16 characters (32 random bytes recommended). In the Supabase SQL Editor, run the following with the real hardware UID and a one-time claim code, then deliver the claim code to the device owner through a separate secure channel:

```sql
insert into public.devices (hardware_uid, friendly_name, claim_code_hash)
values (
  'REPLACE_WITH_HARDWARE_UID',
  'Amuslate Device',
  encode(extensions.digest('REPLACE_WITH_ONE_TIME_RANDOM_CLAIM_CODE', 'sha256'), 'hex')
);
```

The owner signs in to the website and calls the authenticated RPC:

```ts
const { data, error } = await supabase.rpc("claim_device", {
  p_hardware_uid: hardwareUid,
  p_claim_code: oneTimeClaimCode,
  p_friendly_name: "Kitchen Amuslate",
});
// data.device_token is returned once. Store it securely on the device and never log it.
```

The returned device token is a 256-bit random bearer credential. Only its SHA-256 hash is stored in Postgres. The token cannot be retrieved later; reprovision/rotate through a trusted operator process if it is lost. Production firmware should protect the token at rest with the strongest ESP32 flash/NVS protections supported by the selected hardware and threat model.

## Website controls

The authenticated website calls only these owner-scoped RPCs; it must not update `public.devices` directly:

```ts
await supabase.rpc("set_device_location_tracking", {
  p_device_id: deviceId,
  p_enabled: true, // explicit user consent
});

await supabase.rpc("set_device_lost", {
  p_device_id: deviceId,
  p_is_lost: true,
});

// Request a single scan on the next wake (versioned consent draft):
await supabase.rpc("request_device_location_once", { p_device_id: deviceId });

// Mark found / stop lost-mode and one-shot scans:
await supabase.rpc("set_device_lost", {
  p_device_id: deviceId,
  p_is_lost: false,
});
```

Attempting to mark a device lost while location tracking is disabled fails with `location_tracking_opt_out`. Lost mode never changes the tracking preference. Mark found clears both `is_lost` and the pending one-shot request; the device receives the changed directives at its next authenticated check-in. The firmware must not display a lost-mode banner or emit sound/haptics.

## Device check-in protocol

Endpoint: `POST /functions/v1/device-check-in`

Headers:
- `Content-Type: application/json`
- `x-device-token: <one-time-claimed-device-token>`

Send a heartbeat without location fields first. Read the returned `directives` and only scan if they allow it. Echo the exact `location_request_version` from that response in the completed scan.

Example compact scan payload:

```json
{
  "device_id": "REPLACE_WITH_DEVICE_UUID",
  "observed_at": "2026-12-05T20:00:00Z",
  "battery_pct": 82,
  "location_request_version": 7,
  "wifi_aps": [
    { "bssid": "02:11:22:33:44:55", "rssi_dbm": -54, "channel": 6 }
  ],
  "nearby_units": []
}
```

SSID/name fields are rejected. BSSID must be a MAC-formatted address; RSSI must be an integer from -127 through 0 dBm. At most 16 access points and 16 nearby-unit sightings are accepted. The endpoint validates the per-device token before any geolocation-provider request.

While lost mode is active and tracking remains enabled, the device may submit a compact Wi-Fi scan on each successful wake-sync burst. The initial one-shot request is acknowledged/cleared by the first completed scan; lost mode continues wake-bounded scans so the backend can detect meaningful movement. Mark found stops them on the next sync. This is not continuous/background radio tracking.

The function stores raw BSSID/RSSI observations only when tracking is enabled and the device is lost or a one-shot request is pending. Raw check-ins are not selectable by authenticated clients.

## Wi-Fi positioning provider adapter

Set `WIFI_GEOLOCATION_URL`, `WIFI_GEOLOCATION_API_KEY`, and `WIFI_GEOLOCATION_PROVIDER` as Edge Function secrets. The provider endpoint must accept:

```json
{
  "wifiAccessPoints": [
    { "macAddress": "02:11:22:33:44:55", "signalStrength": -54, "channel": 6 }
  ]
}
```

It must return `location.lat`, `location.lng`, and `accuracy` in meters; optional `confidence` is a number from 0 to 1. The current adapter accepts confidence >= 0.70 and accuracy <= 1000 m. Review provider coverage, privacy terms, cost, and retention before enabling it. Without these settings, check-ins still succeed but location remains unavailable.

The database accepts a first fix immediately. Later changes require two nearby candidate observations (within 150 m of each other) and at least 250 m from the last accepted point. This suppresses GPS/Wi-Fi jitter. Alerts are deduplicated through a unique event key and transactional outbox.

## Alert delivery

`dispatch-location-alerts` claims pending outbox rows and POSTs them to `LOCATION_ALERT_WEBHOOK_URL`. It sends:
- `Authorization: Bearer <LOCATION_ALERT_WEBHOOK_SECRET>`
- `Idempotency-Key: <outbox UUID>`

Configure a scheduler (Supabase Cron, CI scheduler, or an external scheduler) to POST to `/functions/v1/dispatch-location-alerts` every few minutes with `x-dispatch-secret: <ALERT_DISPATCH_SECRET>`. The downstream webhook must honor the idempotency key. Failed deliveries are retried up to five times, then marked failed; the audit/outbox history remains in Postgres.

## Secrets and deployment

Copy `supabase/.env.example` to `supabase/.env` (ignored by Git) or set the values in the Dashboard. Prefer the current `SUPABASE_SECRET_KEY` server-side key; the function supports the legacy `SUPABASE_SERVICE_ROLE_KEY` as a fallback. Never put secret keys, provider keys, dispatch secrets, or webhook secrets in browser code, firmware, or committed files.

Typical CLI workflow (check `supabase --help` for your installed CLI version; CLI v3 changes some local/remote defaults):

```bash
supabase --version
supabase login
supabase link --project-ref REPLACE_WITH_PROJECT_REF
supabase migration list --linked
supabase db push --dry-run --linked
supabase db push --linked

supabase secrets set --env-file supabase/.env
supabase functions deploy device-check-in
supabase functions deploy dispatch-location-alerts
```

Before deploying, review the dry-run and ensure the linked project is the intended development/staging project. Do not apply this migration to production without a tested backup and review.

## Match RPCs

Direct client UPDATE privileges on `matches` and `match_players` are revoked. Use:

```ts
await supabase.rpc("submit_move", {
  p_match_id: matchId,
  p_expected_version: currentVersion,
  p_public_state: nextPublicState,
  p_next_active_seat: nextSeat,
  p_private_state: optionalPrivateState ?? null,
});

await supabase.rpc("quit_match", {
  p_match_id: matchId,
  p_mode: "self", // creator: replace own seat with intermediate AI
});

// Creator only:
await supabase.rpc("quit_match", {
  p_match_id: matchId,
  p_mode: "end", // cancel match for everyone
});
```

A stale `p_expected_version` raises SQLSTATE `40001` (`stale_match_version`); clients should reload the latest match and resolve the conflict rather than retrying the stale state. The creator can choose `self` or `end`; every non-creator can only choose `self`, which replaces their seat with intermediate AI.

## Operational notes

- The migration is additive and does not change the original initial migration.
- Location tracking defaults to the existing device preference; no lost-mode action can override an opt-out.
- Device wake-sync responses contain directives only. The firmware should remain silent and must not expose raw scan data in player UI.
- Raw BSSID retention cleanup, a concrete provider contract, downstream notification delivery, device-side secure storage, and end-to-end hardware tests remain deployment/production tasks.
