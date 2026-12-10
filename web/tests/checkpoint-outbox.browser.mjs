import { test, expect } from "@playwright/test";

const OWNER = "00000000-0000-4000-8000-000000000021";
const OTHER = "00000000-0000-4000-8000-000000000022";
const OLD_MATCH = "00000000-0000-4000-8000-000000000023";
const GAME = "connect_four";

test("cloud outbox keeps an exact account-scoped upload across tabs and reloads", async ({ page }) => {
  await page.goto("/");
  async function newClient(target, stage) {
    await target.evaluate(async ({ stage, owner }) => {
      const { AmuslateOnlineClient, IndexedDbCheckpointOutbox } = await import("/src/online-client.mjs");
      const outbox = await IndexedDbCheckpointOutbox.open();
      const isolated = {
        outbox,
        active: owner,
        requests: [],
        mode: stage,
      };
      isolated.client = new AmuslateOnlineClient({
        projectOrigin: "https://amuslate-pairing-test.invalid",
        publishableKey: "test-publishable-key",
        checkpointOutbox: outbox,
        getSession: () => ({
          accountId: isolated.active,
          accessToken: `test.${btoa(JSON.stringify({ sub: isolated.active })).replaceAll("=", "")}.signature`,
        }),
        fetch: async (_url, options) => {
          const payload = JSON.parse(options.body);
          isolated.requests.push(payload);
          if (isolated.mode === "lost") throw new TypeError("Lost acknowledgement");
          if (isolated.mode === "conflict") return Response.json({ code: "PT409" }, { status: 409 });
          return Response.json({
            game_id: payload.p_game_id, action_id: payload.p_action_id,
            revision: payload.p_expected_revision + 1, updated_at: "2026-12-10T12:00:00Z",
          });
        },
      });
      globalThis.checkpointTest = isolated;
    }, { stage, owner: OWNER });
  }

  const otherTab = await page.context().newPage();
  await otherTab.goto("/");
  await newClient(page, "lost");
  await newClient(otherTab, "unexpected");
  const write = { accountId: OWNER, gameId: GAME, expectedRevision: 2, schemaVersion: 1, state: { moves: [1, 2] } };
  const first = await page.evaluate((data) => checkpointTest.client.submitCloudCheckpoint(data), write);
  expect(first.status).toBe("retry");
  expect(first.actionId).toMatch(/^[0-9a-f-]{36}$/);
  const payload = await page.evaluate(() => checkpointTest.requests[0]);
  const simultaneous = await otherTab.evaluate((data) => checkpointTest.client.submitCloudCheckpoint({
    ...data, state: { moves: [5, 6] },
  }), write);
  expect(simultaneous).toEqual({ status: "pending-action", actionId: first.actionId });
  expect(await otherTab.evaluate(() => checkpointTest.requests)).toHaveLength(0);
  await otherTab.close();

  await page.reload();
  await newClient(page, "conflict");
  const scope = { accountId: OWNER, gameId: GAME };
  const switched = await page.evaluate(async ({ owner, other, gameId }) => {
    checkpointTest.active = other;
    const previous = await checkpointTest.client.retryCloudCheckpoint({ accountId: owner, gameId });
    const own = await checkpointTest.client.retryCloudCheckpoint({ accountId: other, gameId });
    checkpointTest.active = owner;
    return { previous, own };
  }, { owner: OWNER, other: OTHER, gameId: GAME });
  expect(switched.previous).toEqual({ status: "sign-in" });
  expect(switched.own).toEqual({ status: "no-pending-action" });
  const conflict = await page.evaluate((data) => checkpointTest.client.retryCloudCheckpoint(data), scope);
  expect(conflict).toEqual({ status: "refresh-save", actionId: first.actionId });
  const committed = await page.evaluate(async (data) => {
    checkpointTest.mode = "acknowledge";
    const result = await checkpointTest.client.retryCloudCheckpoint(data);
    const after = await checkpointTest.client.retryCloudCheckpoint(data);
    return { result, after, requests: checkpointTest.requests };
  }, scope);
  expect(committed.result).toMatchObject({ status: "accepted", actionId: first.actionId, outboxCleared: true });
  expect(committed.after).toEqual({ status: "no-pending-action" });
  expect(committed.requests).toEqual([payload, payload]);
});

test("opening the cloud journal keeps existing match actions readable", async ({ page }) => {
  await page.goto("/");
  const existing = { accountId: OWNER, matchId: OLD_MATCH, actionId: OTHER, kind: "move", expectedVersion: 5, column: 2 };
  const loaded = await page.evaluate(async (action) => {
    const original = await new Promise((resolve, reject) => {
      const open = indexedDB.open("amuslate-online", 1);
      open.onupgradeneeded = () => open.result.createObjectStore("pending-match-actions", {
        keyPath: ["accountId", "matchId"],
      }).add(action);
      open.onerror = () => reject(open.error);
      open.onsuccess = () => resolve(open.result);
    });
    original.close();
    const { IndexedDbCheckpointOutbox, IndexedDbMatchOutbox } = await import("/src/online-client.mjs");
    const cloud = await IndexedDbCheckpointOutbox.open();
    const matches = await IndexedDbMatchOutbox.open();
    try {
      return await matches.load(action.accountId, action.matchId);
    } finally {
      cloud.close();
      matches.close();
    }
  }, existing);
  expect(loaded).toEqual(existing);
});
