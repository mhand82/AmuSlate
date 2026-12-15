// Local PostgreSQL only. Never import from the Edge entry point.
import { readFile } from "node:fs/promises";
import { PGlite } from "@electric-sql/pglite";
const db = new PGlite();
const [one, two, third] = Array.from({ length: 3 }, () => crypto.randomUUID());
await db.exec(`create schema auth; create schema private;create role anon;create role authenticated;create role service_role;
create table auth.users(id uuid primary key);create table private.beta_roster(account_id uuid,number int,label text);
create table private.account_details(account_id uuid);create table public.games(id text primary key,title text, category text, supported_modes text[],min_players integer,max_players integer,is_active boolean);
insert into public.games(id,is_active) values ('connect_four',true);`);
for (let [i, id] of [one, two, third].entries()) {
  await db.exec(
    `insert into auth.users values('${id}');insert into private.beta_roster values('${id}',${i},'Beta User ${i + 1}');insert into private.account_details values('${id}')`,
  );
}
await db.exec(
  await readFile(
    new URL("../../beta/13_online_tables.sql", import.meta.url),
    "utf8",
  ),
);
await db.exec(
  await readFile(
    new URL("../../beta/unified_tables.sql", import.meta.url),
    "utf8",
  ),
);
const bot = crypto.randomUUID();
await db.exec(
  `insert into auth.users values('${bot}');insert into private.beta_roster values('${bot}',-1,'Beta Test Bot');insert into private.account_details values('${bot}')`,
);
const rpc = async (actor, req) =>
  (
    await db.query("select public.online_table_rpc($1,$2) as r", [
      actor,
      JSON.stringify(req),
    ])
  ).rows[0].r;

export { db, one, two, third, rpc };
