# Lost-Device and Silent Check-In Flow

## Purpose and operating contract

Lost-device mode lets an authenticated device owner request a best-effort location estimate from the device's next successful wake/sync. The device is designed to remain silent: no sound, haptic alert, or player-facing lost-mode banner is required. "Silent" describes the device's user interface, not covert access: lost mode is an explicit owner action, is visible in the owner's authenticated web dashboard, and is auditable server-side.

This is not continuous GPS tracking. The ESP32 has no assumed GPS receiver. Location is estimated from nearby Wi-Fi access-point observations and may be unavailable, stale, or inaccurate.

## 1. Website trigger

1. The owner signs in to the Amuslate website and opens the device's management page.
2. The owner selects **Mark as lost** and confirms the action.
3. The website calls an authenticated server-side operation. It must verify that the caller owns the device (or is an authorized administrator), write an audit event, set `is_lost = true`, and set `request_location_next_wake = true`.
4. The website displays a pending state such as "Location requested; waiting for the device to check in." It must not imply that a location is already known.
5. Repeated clicks are idempotent. They must not create duplicate requests or duplicate alerts.

The trigger must not be implemented as an unrestricted browser update to `public.devices`. The current initial schema has admin-only device policies and no device-owner relationship; owner-scoped access and a trusted RPC/Edge Function must be added before this flow can ship. Keep privileged Supabase keys server-side.

## 2. Device behavior at next wake

At the next scheduled or user-initiated wake:

1. Restore the local checkpoint and determine whether a network sync is due.
2. During the bounded Wi-Fi connection window, read the pending lost-mode/request flag through the authenticated device check-in protocol.
3. If a one-shot location request is pending, scan nearby Wi-Fi access points and collect only the minimum useful fields: BSSID, RSSI (dBm), and optionally channel. Do not collect SSIDs by default; they can contain personal information.
4. Include the scan observations, battery percentage, firmware version, request/event identifier, and observation timestamp in the authenticated check-in.
5. Queue the report durably until the server acknowledges it. Use an idempotency key so retries cannot create duplicate check-ins or alerts.
6. Clear the local one-shot request only after the server acknowledges receipt. If the network is unavailable, retain the request and retry at a later wake with bounded backoff.
7. Return to normal deep-sleep behavior. Lost mode must not keep the radio awake or prevent offline play.

The device should not show a lost-mode screen, emit haptics, or make sounds. Do not bypass normal wake limits, battery safeguards, or user-configured connectivity rules.

## 3. Server-side location resolution

The server, not the firmware, resolves Wi-Fi observations to an approximate location:

- Send BSSID/RSSI observations to a configured geolocation provider only from a trusted Edge Function or equivalent server-side component.
- Never embed provider credentials or Supabase service-role/secret keys in firmware or browser code.
- Store the provider, resolution timestamp, confidence/accuracy when available, and a coarse resolved zone or coordinate result. Preserve the raw scan only as long as operationally necessary.
- Treat no result, low confidence, provider errors, and stale observations as **unknown**, not as the device's current location.
- The UI must label the result as an estimate and show when the device observed the networks and when the server resolved them. Do not present Wi-Fi positioning as GPS precision.

Provider choice, data-processing terms, geographic coverage, rate limits, and retention must be reviewed before enabling external resolution in production.

## 4. Change-only location alerts

Create an alert only when a new valid estimate represents a meaningful change from the last accepted estimate:

- Compare normalized location zones or provider coordinates with a configurable movement threshold; do not alert on small coordinate jitter.
- Require adequate provider confidence/accuracy. If confidence is absent or poor, record the check-in but do not send a location-change alert.
- Apply hysteresis: the new zone should be confirmed by a subsequent valid observation, or exceed a larger high-confidence movement threshold, before alerting.
- Deduplicate by device and accepted location transition. Retries of the same check-in must never send another alert.
- The first valid location after enabling lost mode is a **first-fix** event, not a movement alert. Notify the owner once that a location estimate is available.
- Subsequent alerts are sent only for confirmed changes. No alert is sent for unchanged, unknown, low-confidence, or stale locations.
- Apply a quiet/rate limit and retain an in-dashboard event history even if email/push delivery fails.

A lost-mode request is pending until a check-in arrives; a successful check-in with no location result should update the dashboard to "Checked in; location unavailable" rather than leave a misleading spinner.

## 5. Wi-Fi and local breadcrumb logging

### Device-local ring buffer

Keep a bounded breadcrumb ring buffer in LittleFS. Each record should contain:

- monotonic sequence number and wall-clock timestamp when trustworthy;
- wake reason and check-in/request ID;
- scan result summary (BSSID and RSSI, plus channel if used);
- whether the record was queued, acknowledged, or failed;
- optional battery percentage and firmware version.

Do not store SSIDs, payloads, credentials, or unrelated user/game data. Bound the number and age of records, write atomically, and avoid frequent flash writes. RTC memory may hold only a compact cursor/sequence checkpoint; LittleFS is the durable queue. Do not rely on microSD being present.

### Server-side check-in record

The existing `device_checkins` table already has `wifi_aps`, `resolved_location`, `location_changed`, and `checked_in_at` fields. Before production, define a validated JSON shape and add the missing operational fields through a new migration (for example, request ID, firmware version, resolution confidence/provider, and alert/deduplication state). Do not alter an already-applied migration.

BSSID values are persistent network identifiers and can reveal location patterns. Restrict raw observations to trusted server-side processing and authorized device owners, encrypt transport, minimize retention, and never expose raw scan data through public views or logs. Admin access should be audited. The current schema's admin-only check-in policy is a safe baseline; do not broaden it to all authenticated users.

## 6. Required backend boundaries

Before implementation, add a device ownership model (for example, `devices.owner_id` referencing `profiles.id`) and enforce it in trusted server operations. A device must authenticate as that registered device; never trust a client-supplied `device_id` alone.

Recommended server operations:

- `set-device-lost`: authenticated owner/admin action; sets lost mode and creates an auditable request.
- `device-check-in`: device-authenticated ingestion; validates hardware identity, request ID, payload size, BSSID/RSSI bounds, timestamps, and replay/idempotency.
- `resolve-device-location`: server-only provider call; stores normalized estimate and confidence.
- `evaluate-location-change`: transactional comparison, hysteresis, deduplication, and alert-event creation.

The device should not receive broad database write privileges. Use narrowly scoped Edge Functions/RPCs with server-side authorization and least-privilege credentials. Keep raw scans out of application logs.

## 7. Privacy, safety, and acceptance criteria

- Lost mode can be enabled only by the owner or an authorized administrator, and every enable/disable/request is audited.
- The dashboard clearly shows lost mode, pending/last check-in state, estimate timestamp, and location uncertainty.
- A device with tracking disabled must not perform a location scan. Lost-mode activation must not silently override a separate user privacy opt-out; the web flow should explain if tracking is disabled and require an explicit owner decision to enable it.
- Provide **Mark found / Stop location requests**. This clears lost mode and pending one-shot requests server-side; the device applies the change on its next authenticated sync.
- No continuous tracking, background radio polling, or hidden activation without an authenticated owner action.
- No location-change alert for jitter, duplicate retries, unknown/low-confidence results, or stale observations.
- Network outage, provider outage, or low battery must not break normal device operation or destroy queued local state.
- Retention periods for raw BSSIDs, resolved coordinates, and audit events must be configured and documented before production launch.

## Current-schema gap summary

The initial schema contains the beginnings of this feature (`devices.is_lost`, `request_location_next_wake`, `location_tracking_enabled`, and `device_checkins.wifi_aps/resolved_location/location_changed`). It does **not** yet contain device ownership, device authentication, an audit/event queue, location confidence/provider metadata, or change-alert deduplication. Its current device and check-in RLS policies are admin-only, and there is no Edge Function implementing the flow. This document is a design contract, not a claim that lost-device tracking is deployed.
