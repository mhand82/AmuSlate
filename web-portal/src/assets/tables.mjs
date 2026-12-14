import "./games/browser-haptics.js";
const el = (tag, text = "", cls = "") => {
  const x = document.createElement(tag);
  x.textContent = text;
  x.className = cls;
  return x;
};
const button = (text, fn) => {
  const b = el("button", text);
  b.type = "button";
  b.onclick = fn;
  return b;
};
const haptic = window.AmuslateHaptics;
function outcome(row) {
  if (row.status === "pending") return row.seat ? "Invitation" : "Sent";
  if (row.status === "completed")
    return row.winner === -1
      ? "Draw"
      : row.winner === row.seat
        ? "You won"
        : "You lost";
  return row.turn === row.seat ? "Your turn" : "Waiting";
}
export function drawTable(root, row, title, play) {
  const frame = el("div", "", "table-frame"),
    side = el("div", "", "table-side"),
    grid = el("div", "", "table-grid");
  const actions = el("div", "", "table-actions");
  const { width, cells = [], seat, game_slug: g } = row;
  frame.dataset.game = g;
  frame.dataset.version = row.version;
  side.append(
    el("strong", title),
    el("div", (seat ? "Second" : "First") + " · " + outcome(row)),
    el("p", row.info),
  );
  if (row.hand)
    side.append(
      el("strong", "Your hand"),
      el("p", row.hand.join(" · ")),
      el("small", "Opponent holds " + row.remaining),
    );
  if (row.detail) side.append(el("p", row.detail));
  frame.append(side);
  const fire = (a) => play(a.id);
  if (cells.length) {
    frame.prepend(grid);
    grid.style.setProperty("--cols", width);
    grid.style.setProperty("--rows", Math.ceil(cells.length / width));
    const square = ["chess", "checkers"].includes(g);
    let selected;
    const pick = (i) => {
      const targets = row.actions.filter(
        (a) => a.cells[0] === selected && a.cells[1] === i,
      );
      if (targets.length === 1) return fire(targets[0]);
      if (targets.length > 1) {
        const choice = prompt("Promote to Q, R, B or N", "Q")?.toLowerCase();
        const a = targets.find((x) => x.id.endsWith(choice));
        if (a) return fire(a);
      }
      if (g === "mahjong_match" && selected !== undefined) {
        const reversed = row.actions.find(
          (a) => a.cells[0] === i && a.cells[1] === selected,
        );
        if (reversed) return fire(reversed);
      }
      const first = row.actions.find(
        (a) =>
          a.cells[0] === i || (g === "mahjong_match" && a.cells.includes(i)),
      );
      if (first?.cells.length === 1) return fire(first);
      selected = selected === i || !first ? undefined : i;
      paint();
    };
    function paint() {
      for (const [i, b] of [...grid.children].entries()) {
        b.classList.toggle("picked", i === selected);
        b.classList.toggle(
          "target",
          row.actions.some(
            (a) =>
              (a.cells[0] === selected && a.cells[1] === i) ||
              (g === "mahjong_match" &&
                a.cells[1] === selected &&
                a.cells[0] === i),
          ),
        );
      }
    }
    cells.forEach((x, i) => {
      const b = button(x, () => pick(i));
      b.className =
        "table-cell" +
        (square && (i + Math.floor(i / width)) % 2 ? " shaded" : "");
      const coord =
        String.fromCharCode((g === "chess" ? 97 : 65) + (i % width)) +
        (g === "chess" ? 8 - Math.floor(i / 8) : 1 + Math.floor(i / width));
      b.setAttribute("aria-label", coord + " " + x);
      b.title = coord;
      b.disabled = !row.actions.some((a) => a.cells.includes(i));
      if (g === "scrabble") b.style.fontSize = "1.35cqw";
      if (g === "snakes_and_ladders") b.style.fontSize = "1.25cqw";
      grid.append(b);
    });
    if (row.actions.some((a) => a.cells.length === 2))
      side.append(
        el("small", "Select a piece or tile, then its destination or pair."),
      );
  }
  for (const a of row.actions) {
    if (a.cells.length) continue;
    if (a.hint) {
      const field = el("input");
      field.placeholder = a.hint;
      field.setAttribute("aria-label", a.id);
      field.maxLength = 512;
      actions.append(
        field,
        button(a.id, () => play(a.id, field.value.trim())),
      );
    } else actions.append(button(a.id, () => fire(a)));
  }
  root.replaceChildren(frame, actions);
}
export function createTables(config, session, transport, isBusy) {
  const form = document.getElementById("invite-form"),
    game = form.elements.game;
  const root = el("section", "", "online-tables"),
    notice = el("p"),
    list = el("div"),
    arena = el("div"),
    screen = el("div");
  notice.setAttribute("role", "status");
  const toggle = button("", null);
  toggle.id = "haptics-toggle";
  toggle.hidden = true;
  const alerts = el("input");
  alerts.type = "checkbox";
  const label = el(
    "label",
    " Turn notifications on this browser while the lobby is open",
  );
  label.prepend(alerts);
  const scope = "amuslate-tables/" + session.accountId + "/";
  let current,
    alive = true,
    busy = false,
    serial = 0,
    titles = {},
    snapshot,
    seen = new Set();
  try {
    current = sessionStorage.getItem(scope + "open");
    alerts.checked = localStorage.getItem(scope + "alerts") === "on";
  } catch {}
  alerts.onchange = async () => {
    if (
      alerts.checked &&
      "Notification" in window &&
      Notification.permission === "default"
    ) {
      try {
        await Notification.requestPermission();
      } catch {}
    }
    try {
      localStorage.setItem(scope + "alerts", alerts.checked ? "on" : "off");
    } catch {}
  };
  const close = () => {
    current = null;
    snapshot = null;
    arena.hidden = true;
    screen.replaceChildren();
    try {
      sessionStorage.removeItem(scope + "open");
    } catch {}
  };
  arena.hidden = true;
  arena.append(
    screen,
    button("Close board", close),
    button("Forfeit", () => {
      if (snapshot?.status === "active" && confirm("Forfeit this match?"))
        send(snapshot, "forfeit");
    }),
  );
  root.append(label, toggle, notice, arena, list);
  document.getElementById("lobbies").before(root);
  haptic.bind(toggle);
  async function call(data) {
    const r = await transport(config.origin + "/functions/v1/table", {
      method: "POST",
      redirect: "error",
      credentials: "omit",
      signal: AbortSignal.timeout(12000),
      headers: {
        Authorization: "Bearer " + session.accessToken,
        apikey: config.key,
        "Content-Type": "application/json",
      },
      body: JSON.stringify(data),
    });
    if (!r.ok) throw Error();
    return r.json();
  }
  function notify(key, name) {
    if (seen.has(key)) return;
    seen.add(key);
    if (!alerts.checked) return;
    notice.textContent = "Your turn · " + name;
    haptic.effect(10);
    try {
      if (Notification.permission === "granted")
        new Notification("Amuslate", { body: notice.textContent, tag: key });
    } catch {}
  }
  async function open(row, token) {
    const data = await call({ action: "read", id: row.id });
    if (!alive || token !== serial || current !== row.id) return;
    snapshot = data;
    try {
      sessionStorage.setItem(scope + "open", row.id);
    } catch {}
    drawTable(
      screen,
      data,
      titles[data.game_slug] + " · " + row.opponent,
      (command, input) => send(data, "move", { command, input }),
    );
    arena.lastElementChild.hidden = data.status !== "active";
    arena.hidden = false;
  }
  async function refresh(updates = []) {
    if (busy) return game.options.length > 1;
    const token = ++serial;
    try {
      const data = await call({ action: "list" });
      if (!alive || token !== serial) return false;
      titles = data.titles;
      if (game.options.length === 1)
        for (const [id, name] of Object.entries(titles))
          game.add(new Option(name, id));
      for (const u of updates)
        if (["start", "move"].includes(u.kind))
          notify(u.match_id + "/" + u.version, "Connect Four");
      list.replaceChildren();
      for (const row of data.rows) {
        const item = el("div"),
          name = titles[row.game_slug];
        item.dataset.match = row.id;
        item.append(
          el(
            "strong",
            name + " · " + row.opponent + " · " + outcome(row) + " ",
          ),
        );
        if (row.status === "pending") {
          if (row.seat)
            item.append(button("Accept", () => send(row, "accept")));
          item.append(
            button(row.seat ? "Decline" : "Withdraw", () =>
              send(row, "cancel"),
            ),
          );
        } else {
          item.append(
            button(row.status === "active" ? "Resume" : "View result", () => {
              current = row.id;
              snapshot = null;
              void refresh().then(() =>
                arena.scrollIntoView({ block: "nearest" }),
              );
            }),
          );
          if (row.status === "active" && row.turn === row.seat)
            notify(row.id + "/" + row.version, name);
        }
        list.append(item);
      }
      const row = data.rows.find((x) => x.id === current);
      if (!row) close();
      else if (snapshot?.version !== row.version) await open(row, token);
      return true;
    } catch {
      if (alive)
        notice.textContent =
          "Additional games unavailable. Refresh matches to reconnect.";
      return game.options.length > 1;
    }
  }
  async function send(row, action, extra = {}) {
    if (busy || !alive) return;
    busy = true;
    serial++;
    root.inert = true;
    notice.textContent = "Saving…";
    try {
      await call({ action, id: row.id, version: row.version, ...extra });
      if (!alive) return;
      if (action === "accept") {
        current = row.id;
        snapshot = null;
      }
      if (action === "move") seen.add(row.id + "/" + (row.version + 1));
      notice.textContent = action === "invite" ? "Invitation sent." : "Saved.";
      haptic.effect(14);
      if (action === "invite") {
        form.elements.player.value = "";
        try {
          sessionStorage.removeItem(
            scope + extra.game_slug + "/" + extra.player,
          );
        } catch {}
      }
    } catch {
      notice.textContent =
        "Could not confirm that action. Check the latest board and your move.";
      haptic.effect(47);
    } finally {
      busy = false;
      root.inert = false;
      if (alive) await refresh();
    }
  }
  const reconnect = () => {
    if (alive && !isBusy()) void refresh();
  };
  window.addEventListener("online", reconnect);
  return {
    refresh,
    allowBackgroundAlerts: () => alerts.checked,
    invite(game_slug, player) {
      const key = scope + game_slug + "/" + player;
      let id = crypto.randomUUID();
      try {
        id = sessionStorage.getItem(key) || id;
        sessionStorage.setItem(key, id);
      } catch {}
      return send({ id }, "invite", { game_slug, player });
    },
    stop() {
      alive = false;
      serial++;
      root.remove();
      game.length = 1;
      window.removeEventListener("online", reconnect);
    },
  };
}
