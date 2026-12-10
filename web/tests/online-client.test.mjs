import assert from "node:assert/strict";
import test from "node:test";
import { AmuslateOnlineClient } from "../src/online-client.mjs";

const A = "00000000-0000-0000-0000-000000000001";
const B = "00000000-0000-0000-0000-000000000002";
const MATCH = "00000000-0000-0000-0000-000000000003";
const MOVE = { matchId: MATCH, kind: "move", expectedVersion: 4, column: 0 };

function session(accountId) {
  const payload = Buffer.from(JSON.stringify({ sub: accountId })).toString("base64url");
  return { accountId, accessToken: `test.${payload}.signature` };
}

function fixture(handler) {
  const records = new Map();
  const calls = [];
  let active = session(A);
  let id = 0;
  const outbox = {
    async load(accountId, matchId) { return records.get(`${accountId}:${matchId}`); },
    async stage(action) {
      const scope = `${action.accountId}:${action.matchId}`;
      if (!records.has(scope)) records.set(scope, structuredClone(action));
      return records.get(scope);
    },
    async discard(accountId, matchId, actionId) {
      const scope = `${accountId}:${matchId}`;
      return records.get(scope)?.actionId === actionId && records.delete(scope);
    },
  };
  const client = new AmuslateOnlineClient({
    projectOrigin: "https://example.test", publishableKey: "test-publishable-key",
    getSession: async () => active, outbox,
    makeActionId: () => `00000000-0000-0000-0001-${String(++id).padStart(12, "0")}`,
    fetch: async (url, options) => {
      const call = { url, ...options, payload: JSON.parse(options.body) };
      calls.push(call);
      return handler(call, { records, calls, setSession: (value) => { active = value; } });
    },
  });
  return { client, records, calls, outbox, setSession: (value) => { active = value; } };
}

function ack(request) {
  return Response.json({
    match_id: request.p_match_id,
    action_id: request.p_action_id,
    version: request.p_expected_version + 1,
  });
}

test("persists before send and reuses exact payload after an ambiguous result", async () => {
  const { client, calls, records } = fixture(({ payload, headers, redirect }, model) => {
    assert.equal(model.records.get(`${A}:${MATCH}`).actionId, payload.p_action_id);
    assert.equal(headers.Authorization, `Bearer ${session(A).accessToken}`);
    assert.equal(headers.apikey, "test-publishable-key");
    assert.equal(redirect, "error");
    // The transport fails after the first request. It may have committed.
    if (model.calls.length === 1) throw new TypeError("network interrupted");
    return ack(payload);
  });
  const first = await client.submit(MOVE);
  assert.equal(first.status, "retry");
  assert.equal(records.size, 1);
  assert.deepEqual(await client.submit({ ...MOVE, column: 1 }), {
    status: "pending-action", actionId: first.actionId,
  });
  assert.equal(calls.length, 1);
  const result = await client.retry(MATCH);
  assert.equal(result.status, "accepted");
  assert.equal(result.outboxCleared, true);
  assert.deepEqual(calls[1].payload, calls[0].payload);
  assert.equal(records.size, 0);
});

test("stale version retains the exact action until explicit reconciliation", async () => {
  const { client, calls, records } = fixture(() => Response.json({ code: "40001" }, { status: 500 }));
  const result = await client.submit(MOVE);
  assert.equal(result.status, "refresh-match");
  assert.equal(records.size, 1);
  assert.equal(await client.discardPending(MATCH, B), false);
  assert.equal(await client.discardPending(MATCH, result.actionId), true);
  assert.deepEqual(await client.retry(MATCH), { status: "no-pending-action" });
  assert.equal(calls.length, 1);
});

test("malformed receipts and wrong acknowledgement versions cannot clear the journal", async () => {
  const { client, records } = fixture(({ payload }) => Response.json({
    match_id: payload.p_match_id,
    action_id: payload.p_action_id,
    version: payload.p_expected_version + 2,
  }));
  assert.equal((await client.submit(MOVE)).status, "retry");
  assert.equal(records.size, 1);
});

test("never sends a pending action under another account or mismatched JWT", async () => {
  const { client, setSession, calls, records } = fixture(() => { throw new TypeError("offline"); });
  assert.equal((await client.submit(MOVE)).status, "retry");
  setSession(session(B));
  assert.equal((await client.retry(MATCH)).status, "no-pending-action");
  setSession({ accountId: A, accessToken: session(B).accessToken });
  assert.equal((await client.retry(MATCH)).status, "sign-in");
  assert.equal(calls.length, 1);
  assert.equal(records.size, 1);
});

test("drops a response when the human session changes during a request", async () => {
  const { client, records } = fixture(({ payload }, model) => {
    model.setSession(session(B));
    return ack(payload);
  });
  assert.deepEqual(await client.submit(MOVE), { status: "sign-in" });
  assert.equal(records.size, 1);
});

test("uses the server snapshot and forwards an exact pagination cursor", async () => {
  const { client, calls } = fixture(({ url }) => url.endsWith("/list_authoritative_matches")
    ? Response.json([{ match_id: MATCH, version: 8 }])
    : Response.json({ match_id: MATCH, version: 8, active_seat: null, status: "cancelled" }));
  assert.equal((await client.snapshot(MATCH)).data.version, 8);
  const timestamp = "2026-12-10T17:00:00.123456+00:00";
  assert.equal((await client.list({ limit: 10, beforeCreatedAt: timestamp, beforeMatchId: MATCH })).status,
    "accepted");
  assert.deepEqual(calls.at(-1).payload, { p_limit: 10, p_before_created_at: timestamp, p_before_match_id: MATCH });
  assert.equal((await client.list({ beforeMatchId: MATCH })).status, "invalid-request");
});

test("account calls share the human session and honor a null directory result", async () => {
  const { client, calls } = fixture(({ url }) => Response.json(url.endsWith("/find_player_by_username")
    ? null : { account_id: A, username: "sam_hill", display_preference: "first_name" }));
  const registered = await client.register({ firstName: "Sam", lastName: "Hill", username: "sam_hill" });
  assert.equal(registered.data.account_id, A);
  assert.equal(calls[0].payload.p_display_preference, "username");
  assert.equal((await client.setDisplayPreference("first_name")).data.display_preference, "first_name");
  assert.deepEqual(await client.findUsername("Unknown"), { status: "accepted", data: null });
});

test("rejects insecure project origins and does not send if outbox staging fails", async () => {
  assert.throws(() => new AmuslateOnlineClient({ projectOrigin: "http://example.test", publishableKey: "test" }),
    /HTTPS/);
  const { client, outbox, calls } = fixture(() => { throw new Error("request must not be sent"); });
  outbox.stage = async () => { throw new Error("storage unavailable"); };
  assert.equal((await client.submit(MOVE)).status, "storage-error");
  assert.equal(calls.length, 0);
});

test("binds its default fetch to the browser global and sets a request timeout", async () => {
  const nativeFetch = globalThis.fetch;
  globalThis.fetch = async function (_url, options) {
    assert.equal(this, globalThis);
    assert.ok(options.signal instanceof AbortSignal);
    return Response.json({ match_id: MATCH, version: 7 });
  };
  try {
    const client = new AmuslateOnlineClient({
      projectOrigin: "https://example.test", publishableKey: "test-publishable-key",
      getSession: async () => session(A),
    });
    assert.equal((await client.snapshot(MATCH)).data.version, 7);
  } finally {
    globalThis.fetch = nativeFetch;
  }
});

test("uses the owner session for pairing, listing and revocation without persisting credentials", async () => {
  const { client, calls, records } = fixture(({ url, headers }) => {
    assert.equal(headers.Authorization, `Bearer ${session(A).accessToken}`);
    if (url.endsWith("/confirm_device_pairing")) return Response.json({ device_id: MATCH, state: "paired" });
    if (url.endsWith("/list_my_paired_devices")) return Response.json([{ device_id: MATCH }]);
    if (url.endsWith("/revoke_device_pairing")) return Response.json(true);
    assert.fail(`unexpected request ${url}`);
  });
  assert.equal((await client.confirmDevicePairing({ hardwareUid: "ESP32-TEST", displayCode: "bad" })).status,
    "invalid-request");
  const confirm = await client.confirmDevicePairing({
    hardwareUid: "ESP32-TEST", displayCode: "42B1-A98C-6B21-30DA", friendlyName: "Console",
  });
  assert.equal(confirm.data.device_id, MATCH);
  assert.deepEqual(calls[0].payload, {
    p_hardware_uid: "ESP32-TEST", p_display_code: "42b1a98c6b2130da", p_friendly_name: "Console",
  });
  assert.deepEqual((await client.listMyPairedDevices({ beforeDeviceId: MATCH })).data, [{ device_id: MATCH }]);
  assert.equal((await client.revokeDevicePairing(MATCH)).data, true);
  assert.equal(records.size, 0);
});
