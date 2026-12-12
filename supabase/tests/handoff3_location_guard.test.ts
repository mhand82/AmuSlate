import { test } from "node:test";
import assert from "node:assert/strict";
import { resolveAuthorizedScan } from "../functions/device-check-in/location_guard.ts";

test("current opted-out, found, and unavailable directives block the provider", async () => {
  let calls = 0;
  for (const directives of [
    { location_directive_id: "submitted", location_tracking_enabled: false, is_lost: true, request_location_next_wake: true },
    { location_directive_id: "submitted", location_tracking_enabled: true, is_lost: false, request_location_next_wake: false },
    { location_directive_id: "submitted", location_tracking_enabled: "true", is_lost: true },
    { location_directive_id: "replacement", location_tracking_enabled: true, is_lost: true },
    null,
  ]) {
    const result = await resolveAuthorizedScan(["synthetic"], true, "submitted", async () => directives,
      async () => ++calls);
    assert.equal(result, null);
  }
  assert.equal(calls, 0);
});

test("only an authorized completed scan reaches the provider", async () => {
  let calls = 0;
  const authorize = async () => ({
    location_directive_id: "submitted", location_tracking_enabled: true, request_location_next_wake: true,
  });
  const resolve = async (observations: string[]) => {
    calls++;
    return observations.length;
  };
  assert.equal(await resolveAuthorizedScan(["synthetic"], false, "submitted", authorize, resolve), null);
  assert.equal(await resolveAuthorizedScan([], true, "submitted", authorize, resolve), null);
  assert.equal(await resolveAuthorizedScan(["synthetic"], true, null, authorize, resolve), null);
  assert.equal(await resolveAuthorizedScan(["synthetic"], true, "submitted", authorize, resolve), 1);
  assert.equal(calls, 1);
});
