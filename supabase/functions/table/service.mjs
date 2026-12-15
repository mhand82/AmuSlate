import { check } from "./common.mjs";
import { botTurn } from "./bot.mjs";
import { start, move, project, titles } from "./engine.mjs";
// The transport supplies actor, never the request body. Only projections leave this boundary.
export async function serve(
  actor,
  {
    action,
    id,
    version,
    game_slug,
    player,
    command,
    input,
    protocol,
    message_id,
    phrase,
  },
  rpc,
) {
  check(actor);
  const call = (op, data = {}) => rpc(actor, { op, id, ...data });
  if (action === "list") {
    const rows = await rpc(actor, { op: "list" });
    if (protocol === 2)
      return { titles, rows, enabled: await rpc(actor, { op: "catalog" }) };
    const { connect_four, ...legacy } = titles;
    return {
      titles: legacy,
      rows: rows.filter((r) => r.game_slug !== "connect_four"),
    };
  }
  check(typeof id === "string" && /^[0-9a-f-]{36}$/i.test(id));
  if (action === "invite") {
    check(typeof player === "string" && player.length <= 80);
    return call("invite", {
      state: start(game_slug),
      player,
      bot: player === "Beta Test Bot",
    });
  }
  if (action === "message") return call("message", { message_id, phrase });
  let row = await call("read");
  let { seat, status, state } = row;
  check(state.rules_version === 1);
  if (action === "read") check(status === "active" || status === "completed");
  if (action === "read")
    return {
      id,
      status,
      version: row.version,
      bot: !!row.bot,
      messages: row.messages || [],
      ...project(state, seat, status === "active"),
    };
  check(version === row.version);
  if (status === "pending") {
    check(action === "cancel" || (action === "accept" && seat === 1));
    status = action === "accept" ? "active" : "cancelled";
  } else {
    check(status === "active");
    if (action === "forfeit") {
      state.winner = 1 - seat;
      state.forfeit = seat;
    } else {
      check(action === "move");
      state = move(state, seat, command, input);
      if (row.bot) state = botTurn(state);
    }
    if (state.winner !== null) status = "completed";
  }
  return call("commit", { version, action, status, state, command, input });
}
