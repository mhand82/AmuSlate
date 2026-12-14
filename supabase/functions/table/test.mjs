import test from "node:test";
import assert from "node:assert/strict";
import { tableHeaders } from "./origins.mjs";

import { db, one, two, third, rpc } from "./fixture.mjs";
import { serve } from "./service.mjs";
import { start, titles } from "./engine.mjs";
test("private RPC and daily exclusions", async () => {
  assert.equal(
    (
      await db.query(
        "select has_function_privilege('authenticated','public.online_table_rpc(uuid,jsonb)','execute') as ok",
      )
    ).rows[0].ok,
    false,
  );
  for (let g of [
    "crosswords",
    "solitaire",
    "sudoku",
    "word_solitaire",
    "wordle",
    "__proto__",
  ])
    assert.throws(() => start(g));
  assert.equal(Object.keys(titles).length, 23);
});
for (const game_slug in titles)
  test(game_slug, async () => {
    const id = crypto.randomUUID();
    const run = (actor, action, version, command) =>
      serve(
        actor,
        { id, action, game_slug, version, command, player: "Beta User 2" },
        rpc,
      );
    await run(one, "invite");
    await run(one, "invite");
    await assert.rejects(run(one, "read"));
    await assert.rejects(run(two, "read"));
    await assert.rejects(run(one, "accept", 0));
    await assert.rejects(run(third, "read"));
    await assert.rejects(run(one, "move", 0, "Roll"));
    await run(two, "accept", 0);
    await assert.rejects(run(third, "read"));
    await assert.rejects(run(third, "forfeit", 1));
    const a = await run(one, "read"),
      b = await run(two, "read");
    assert.equal(b.actions.length, 0);
    assert(!("hands" in a || "deck" in a || "state" in a));
    const cmd = a.actions.find((x) => !x.hint && x.id !== "Fold").id;
    await assert.rejects(run(two, "move", 1, cmd));
    await assert.rejects(run(one, "move", 1, "forged"));
    const race = await Promise.allSettled([
      run(one, "move", 1, cmd),
      run(one, "move", 1, cmd),
    ]);
    assert.equal(race.filter((x) => x.status === "fulfilled").length, 1);
    const fresh = await run(two, "read");
    assert.equal(fresh.version, 2);
    assert.deepEqual(await run(two, "read"), fresh);
    await assert.rejects(run(one, "move", 1, cmd));
    await run(two, "forfeit", 2);
    assert.equal((await run(one, "read")).winner, 0);
    await assert.rejects(run(one, "forfeit", 3));
  });

test("CORS permits both protected aliases and isolates every response", () => {
  const beta = "https://amuslate-beta.amuslate-preview.pages.dev";
  const stage = "https://multiplayer-stage.amuslate-preview.pages.dev";
  const header = "Access-Control-Allow-Origin";
  for (const origin of [beta, stage]) {
    const headers = tableHeaders(origin);
    assert.equal(headers.get(header), origin);
    assert.equal(headers.get("Vary"), "Origin");
    assert.equal(headers.get("Cache-Control"), "no-store");
  }
  for (const origin of [
    null,
    "null",
    beta + ".invalid",
    "https://other.amuslate-preview.pages.dev",
  ]) {
    assert.equal(tableHeaders(origin).get(header), null);
  }
  assert.equal(tableHeaders(beta, stage).get(header), null);
  assert.equal(tableHeaders(stage, beta + ", " + stage).get(header), stage);
});
