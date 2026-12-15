import "./games/browser-haptics.js";
import { libraryBoard } from "./library-board.mjs";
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
// Version 1 sends both score columns in seat order, including on waiting turns.
function drawYahtzee(frame, row, title, play) {
  const info = row.info?.match(/^Roll (\d)\/3 · Scores (\d+) \/ (\d+)$/);
  const scores = row.detail
    ?.split(" · ")
    .map((line) => line.match(/^(.+) (–|\d+)\/(–|\d+)$/));
  // Preserve the standard controls if the server changes its display format.
  if (!info || scores?.length !== 13 || scores.some((s) => !s)) return false;
  const actions = new Map(row.actions.map((a) => [a.id, a]));
  const order = [row.seat, 1 - row.seat];
  const header = el("div", "", "yt-header");
  header.append(el("strong", title), el("strong", outcome(row)));
  const tray = el("div", "", "yt-tray");
  const pips = ["", "5", "19", "159", "1379", "13579", "134679"];
  for (let i = 0; i < 5; i++) {
    const cell = row.cells[i] || "";
    const held = cell.startsWith("[");
    const value = Number(cell.replace(/[\[\]]/g, ""));
    const action = actions.get("Hold " + (i + 1));
    const die = button("", () => play(action.id));
    die.className = "table-cell yt-die";
    die.disabled = !action;
    die.setAttribute("aria-pressed", String(held));
    die.setAttribute(
      "aria-label",
      "Die " + (i + 1) + ", " + (value || "unrolled"),
    );
    const face = el("span", value ? "" : "?");
    for (const point of pips[value]) {
      const dot = el("i");
      dot.style.gridArea =
        Math.ceil(point / 3) + " / " + (((point - 1) % 3) + 1);
      face.append(dot);
    }
    die.append(face, el("small", held ? "Held" : action ? "Hold" : ""));
    tray.append(die);
  }
  const controls = el("div", "", "yt-controls");
  controls.append(el("strong", "Roll " + info[1] + "/3"));
  if (actions.has("Roll")) {
    const roll = button(+info[1] ? "Roll again" : "Roll dice", () =>
      play("Roll"),
    );
    roll.className = "table-cell yt-roll";
    controls.append(roll);
  }
  if (row.actions.length && +info[1])
    controls.append(
      el(
        "small",
        +info[1] < 3
          ? "Tap dice to hold or release, or choose a score."
          : "Choose a score.",
      ),
    );
  frame.append(header, tray, controls);
  const cards = el("div", "", "yt-cards");
  for (const [section, rows] of [
    ["Upper", scores.slice(0, 6)],
    ["Lower", scores.slice(6)],
  ]) {
    const table = el("table");
    const labels = table.createTHead().insertRow();
    for (const label of [section, "You", "Rival"])
      labels.append(el("th", label));
    const body = table.createTBody();
    for (const [, name, first, second] of rows) {
      const tr = body.insertRow();
      tr.append(el("th", name));
      for (const seat of order) {
        const td = tr.insertCell();
        const action =
          seat === row.seat &&
          row.actions.find((a) => a.id.startsWith(name + " +"));
        if (action) {
          const pick = button(action.id.slice(name.length + 1), () =>
            play(action.id),
          );
          pick.className = "table-cell";
          pick.setAttribute("aria-label", action.id);
          td.append(pick);
        } else td.textContent = [first, second][seat];
      }
    }
    if (section === "Upper") {
      const total = body.insertRow();
      total.append(el("th", "Total score"));
      for (const seat of order) total.insertCell().textContent = info[2 + seat];
      total.className = "yt-total";
    }
    cards.append(table);
  }
  frame.append(cards);
  frame.classList.add("yt-board");
  return true;
}
// Only turn a piece into a move when the server offers that exact command.
// Cards with multiple outcomes (wild colours, domino ends) reveal a choice.
function rackFor(row, play, actions, used) {
  const rack = el("div", "", "piece-rack");
  const choices = el("div", "", "piece-choices");
  const g = row.game_slug;
  for (const piece of row.hand) {
    const value = String(piece);
    const legal = row.actions.filter(
      ({ id, hint }) =>
        !hint &&
        (id === value ||
          id === "Discard " + value ||
          (["uno", "dominoes"].includes(g) && id.startsWith(value + " "))),
    );
    const tile = legal.length
      ? button("", () => {
          if (legal.length === 1) return play(legal[0].id);
          choices.replaceChildren(
            ...legal.map((a) => button(a.id, () => play(a.id))),
          );
          choices.firstChild.focus();
        })
      : el("span");
    for (const a of legal) used.add(a.id);
    tile.className = "game-piece table-cell";
    tile.setAttribute("aria-label", legal.length === 1 ? legal[0].id : value);
    if (g === "dominoes" || g === "liars_dice") {
      for (const n of value)
        tile.append(el("span", +n ? "⚀⚁⚂⚃⚄⚅"[n - 1] : " "));
    } else if (/^[2-9TJQKA][♣♦♥♠]$/.test(value)) {
      tile.append(
        el("b", value[0] === "T" ? "10" : value[0]),
        el("span", value[1]),
      );
    } else tile.textContent = value;
    rack.append(tile);
  }
  if (used.size) rack.setAttribute("aria-label", "Select a playable piece");
  actions?.append(choices);
  return rack;
}

function publicPieces(row) {
  const patterns = {
    blackjack: /^Dealer (.+?)(?: ·|$)/,
    texas_holdem: /^Board (.+?)(?: ·|$)/,
    hearts: /Lead (.+)$/,
    spades: /Lead (.+)$/,
    uno: /^Top (\S+)/,
    dominoes: /Chain (.+)$/,
    phase10: /Discard (\S+)/,
    mahjong: /Discard (\S+)/,
  };
  const shown = patterns[row.game_slug]?.exec(row.info)?.[1];
  if (!shown || ["–", "Open", "Preflop"].includes(shown)) return null;
  const hand = shown.split(/(?: · | )/);
  return rackFor(
    { game_slug: row.game_slug, hand, actions: [] },
    null,
    null,
    new Set(),
  );
}

export function drawTable(root, row, title, play) {
  const frame = el("div", "", "table-frame"),
    side = el("div", "", "table-side"),
    grid = el("div", "", "table-grid");
  const actions = el("div", "", "table-actions");
  const { width, cells = [], seat, game_slug: g } = row;
  frame.dataset.game = g;
  frame.dataset.version = row.version;
  if (g === "yahtzee" && drawYahtzee(frame, row, title, play)) {
    root.replaceChildren(frame);
    return;
  }
  side.append(
    el("strong", title),
    el("div", (seat ? "Second" : "First") + " · " + outcome(row)),
    el("p", row.info),
  );
  const used = new Set();
  const centre = publicPieces(row);
  if (centre) side.append(centre);
  if (row.hand)
    side.append(
      el("strong", "Your hand"),
      rackFor(row, play, actions, used),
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
      const drop =
        g === "connect_four" &&
        row.actions.find((a) => a.cells[0] % 7 === i % 7);
      const b = button(x, () => (drop ? fire(drop) : pick(i)));
      b.className =
        "table-cell" +
        (square && (i + Math.floor(i / width)) % 2 ? " shaded" : "");
      const coord =
        String.fromCharCode((g === "chess" ? 97 : 65) + (i % width)) +
        (g === "chess" ? 8 - Math.floor(i / 8) : 1 + Math.floor(i / width));
      b.setAttribute("aria-label", coord + " " + x);
      b.title = coord;
      b.disabled = !drop && !row.actions.some((a) => a.cells.includes(i));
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
    if (a.cells.length || used.has(a.id)) continue;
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
  let unified = false;
  const chat = el("details");
  const summary = el("summary", "Match messages");
  const preferences = el("details");
  preferences.className = "play-settings";
  preferences.append(el("summary", "Settings"));
  const transcript = el("ol");
  transcript.setAttribute("aria-live", "polite");
  chat.append(summary, transcript);
  for (const phrase of ["Good move!", "Congrats!", "Thoughts?"])
    chat.append(
      button(phrase, () =>
        send(snapshot, "message", { phrase, message_id: crypto.randomUUID() }),
      ),
    );
  let current,
    alive = true,
    busy = false,
    serial = 0,
    titles = {},
    snapshot,
    seen = new Set();
  try {
    if (!location.hash || location.hash.startsWith("#play-") || location.hash==="#continue")
      current = localStorage.getItem(scope + "open");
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
    const returning = !arena.hidden;
    if (!arena.hidden) {
      if (location.hash.startsWith("#play-"))
        history.replaceState(null, "", "#online");
      document.title = "Online matches | Amuslate";
    }
    const leaving = current;
    current = null;
    snapshot = null;
    arena.hidden = true;
    screen.replaceChildren();
    if (returning) {
      root.prepend(label, toggle);
      preferences.open = false;
    }
    chat.open = false;
    transcript.replaceChildren();
    if (returning) {
      document.getElementById("refresh")?.focus({ preventScroll: true });
      window.scrollTo(0, 0);
    }
    try {
      if(leaving && localStorage.getItem(scope+"open")===leaving) localStorage.removeItem(scope + "open");
    } catch {}
  };
  arena.hidden = true;
  arena.className = "game-page";
  notice.className = "game-notice";
  arena.tabIndex = -1;
  arena.setAttribute("role", "region");
  arena.append(
    button("Back to matches", close),
    preferences,
    chat,
    screen,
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
      body: JSON.stringify({ ...data, protocol: 2 }),
    });
    if (!r.ok) throw Error();
    return r.json();
  }
  function notify(key, name, event = "Your turn") {
    if (seen.has(key)) return;
    seen.add(key);
    if (!alerts.checked) return;
    notice.textContent = event + " · " + name;
    haptic.effect(10);
    try {
      if (Notification.permission === "granted")
        new Notification("Amuslate", { body: notice.textContent, tag: key });
    } catch {}
  }
  async function open(row, token) {
    const data = await call({ action: "read", id: row.id });
    if (!alive || token !== serial || current !== row.id) return;
    const entering = !snapshot;
    const redraw = entering || snapshot.version !== data.version;
    if (redraw) {
      const next = el("div");
      drawTable(
        next,
        data,
        titles[data.game_slug] + " · " + row.opponent,
        (command, input) => send(data, "move", { command, input }),
      );
      try {
        await libraryBoard(
          next,
          data,
          row.opponent,
          close,
          () => refresh(),
          () => {
            chat.open = true;
            summary.focus();
          },
        );
      } catch (error) {
        console.warn("Using compatible board", error.message);
      }
      if (!alive || token !== serial || current !== row.id) return;
      screen.replaceChildren(next);
    }
    data.last_message = row.last_message;
    snapshot = data;
    try {
      if(data.status==="active") localStorage.setItem(scope + "open", row.id);
      else if(localStorage.getItem(scope+"open")===row.id) localStorage.removeItem(scope+"open");
    } catch {}
    chat.hidden = !!data.bot;
    transcript.replaceChildren(
      ...(data.messages || []).map((m) =>
        el("li", (m.mine ? "You" : row.opponent) + " · " + m.phrase),
      ),
    );
    summary.textContent = "Match messages (" + transcript.children.length + ")";
    for (const b of chat.querySelectorAll("button"))
      b.disabled = data.status !== "active";
    arena.lastElementChild.hidden = data.status !== "active";
    arena.hidden = false;
    arena.setAttribute(
      "aria-label",
      titles[data.game_slug] + " match · " + outcome(data),
    );
    if (entering) {
      preferences.append(label, toggle);
      const hash = "#play-" + data.game_slug;
      if (location.hash !== hash) history.pushState(null, "", hash);
      document.title = titles[data.game_slug] + " | Amuslate";
      arena.focus({ preventScroll: true });
      window.scrollTo(0, 0);
    }
  }
  async function refresh(updates = []) {
    if (busy) return [...game.options].some((o) => !o.disabled);
    const token = ++serial;
    try {
      const data = await call({ action: "list" });
      if (!alive || token !== serial) return false;
      titles = data.titles;
      unified = Array.isArray(data.enabled) && !!titles.connect_four;
      if (game.options.length === 1)
        for (const [id, name] of Object.entries(titles))
          if (id !== "connect_four") game.add(new Option(name, id));
      if (unified) {
        for (const option of game.options)
          option.disabled = !data.enabled.includes(option.value);
        if (game.selectedIndex < 0 || game.selectedOptions[0]?.disabled)
          game.selectedIndex = [...game.options].findIndex((o) => !o.disabled);
      }
      for (const u of updates)
        if (["start", "move"].includes(u.kind))
          notify(u.match_id + "/" + u.version, "Connect Four");
      list.replaceChildren();
      for (const row of data.rows) {
        const item = el("div"),
          name = titles[row.game_slug];
        item.dataset.match = row.id;
        if(row.status==='active' && row.turn===row.seat)item.classList.add('my-turn');
        item.append(
          el(
            "strong",
            name + " · " + row.opponent + " · " + outcome(row) + " ",
          ),
        );
        if (row.status === "pending") {
          if (row.seat)
            notify(row.id + "/invite", name, "Invitation from " + row.opponent);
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
              void refresh();
            }),
          );
          if (row.status === "active" && row.turn === row.seat)
            notify(row.id + "/" + row.version, name);
        }
        list.append(item);
      }
      const row = data.rows.find((x) => x.id === current);
      if (!row) close();
      else if (
        snapshot?.version !== row.version ||
        snapshot?.last_message !== row.last_message
      )
        await open(row, token);
      return [...game.options].some((o) => !o.disabled);
    } catch {
      if (alive && token === serial)
        notice.textContent =
          "Additional games unavailable. Refresh matches to reconnect.";
      return [...game.options].some((o) => !o.disabled);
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
      if (
        action === "accept" ||
        (action === "invite" && extra.player === "Beta Test Bot")
      ) {
        current = row.id;
        snapshot = null;
      }
      if (action === "move") seen.add(row.id + "/" + (row.version + 1));
      notice.textContent =
        action === "invite" && extra.player !== "Beta Test Bot"
          ? "Invitation sent."
          : "Saved.";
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
  const leaveOnBack = () => {
    if (current && !location.hash.startsWith("#play-")) close();
  };
  window.addEventListener("popstate", leaveOnBack);
  return {
    unified: () => unified,
    available: () => [...game.options].some((o) => !o.disabled),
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
      window.removeEventListener("popstate", leaveOnBack);
    },
  };
}
