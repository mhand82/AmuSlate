import test from "node:test";
import assert from "node:assert/strict";
import { readFile } from "node:fs/promises";
import { PGlite } from "@electric-sql/pglite";
import { serve } from "./service.mjs";
import { start, move, project, titles } from "./engine.mjs";
const db = new PGlite();
const [one, two, third] = Array.from({ length: 3 }, () => crypto.randomUUID());
await db.exec(`create schema auth; create schema private;create role anon;create role authenticated;create role service_role;
create table auth.users(id uuid primary key);create table private.beta_roster(account_id uuid,number int,label text);
create table private.account_details(account_id uuid);create table public.games(id text,is_active boolean);`);
for (let [i, id] of [one, two, third].entries()) {
  await db.exec(
    `insert into auth.users values('${id}');insert into private.beta_roster values('${id}',${i},'Player ${i}');insert into private.account_details values('${id}')`,
  );
}
await db.exec(
  await readFile(
    new URL("../../beta/12_online_tables.sql", import.meta.url),
    "utf8",
  ),
);
const rpc = async (actor, req) =>
  (
    await db.query("select public.online_table_rpc($1,$2) as r", [
      actor,
      JSON.stringify(req),
    ])
  ).rows[0].r;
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
        { id, action, game_slug, version, command, player: "Player 1" },
        rpc,
      );
    await run(one, "invite");
    await run(one, "invite");
    await assert.rejects(run(one, "accept", 0));
    await assert.rejects(run(third, "read"));
    await assert.rejects(run(one, "move", 0, "Roll"));
    await run(two, "accept", 0);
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
