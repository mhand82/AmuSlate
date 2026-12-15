// Import only the trusted library's display markup. Offline scripts, handlers
// and setup dialogs never run against a server-owned match.
const cache = new Map();
const files = { chess: "chess_game", go: "go_v01", mahjong: "mahjong_v01" };
const gridIds = {
  connect_four: "c4Board",
  chess: "chessBoard",
  checkers: "chkBoard",
  backgammon: "bgBoard",
  dots_and_boxes: "dabBoard",
  go: "goWrap",
  gomoku: "gomPts",
  othello: "othBoard",
  tictactoe: "tttBoard",
  scrabble: "scrab-board",
  mahjong_match: "mj-board",
  snakes_and_ladders: "snl-board",
  parcheesi: "par-track",
};
async function source(g) {
  if (cache.has(g)) return cache.get(g);
  const path = (files[g] || g + "_v1") + ".html";
  const catalog = document.querySelector(
    'template[data-route="player.html"]',
  )?.content;
  const link = catalog?.querySelector('a[href$="/' + path + '"]');
  if (!link) throw Error("Library entry missing");
  const url = new URL(link.getAttribute("href"), location.href);
  if (
    url.origin !== location.origin ||
    !url.pathname.includes("/assets/games/")
  )
    throw Error("Unknown library path");
  // Pages redirects the catalog's .html URLs to extensionless paths.
  const response = await fetch(url, { signal: AbortSignal.timeout(8000) });
  const final = new URL(response.url);
  if (!response.ok || final.origin !== url.origin ||
      ![url.pathname, url.pathname.slice(0,-5)].includes(final.pathname))
    throw Error("Library unavailable");
  const doc = new DOMParser().parseFromString(
    await response.text(),
    "text/html",
  );
  const layout = doc.querySelector("#viewport-wrap,#amuslate-viewport");
  if (!layout) throw Error("No library board");
  const rules = layout
    .querySelector("#modal-rules .modal-body")
    ?.textContent.trim();
  layout
    .querySelectorAll(
      "script,iframe,object,embed,link,form,style,.modal-backdrop,.modal-overlay,dialog",
    )
    .forEach((n) => n.remove());
  for (const n of [layout, ...layout.querySelectorAll("*")]) {
    for (const a of [...n.attributes])
      if (/^on|^(href|src|srcdoc|action|formaction)$/i.test(a.name))
        n.removeAttribute(a.name);
  }
  const entry = {
    rules,
    layout,
    css: [...doc.querySelectorAll("style")]
      .find(
        (s) =>
          s.textContent.includes("--ink-dark:") ||
          s.textContent.includes("--ink-dark :"),
      )
      .textContent.replaceAll(":root", ":host"),
  };
  cache.set(g, entry);
  return entry;
}
function node(tag, text, cls = "") {
  const n = document.createElement(tag);
  n.className = cls;
  if (text != null) n.textContent = text;
  return n;
}
function control(label, fn, cls = "btn") {
  const b = node("button", label, cls);
  b.type = "button";
  b.onclick = fn;
  return b;
}
function scorecard(work, frame, data) {
  const q = (s) => work.querySelector(s);
  const rows = frame.querySelectorAll("table");
  const label = q("#ai-score");
  label.hidden = false;
  label.textContent =
    "YOU / OPPONENT   ·   " +
    [...frame.querySelectorAll(".yt-total td")]
      .map((td) => td.textContent)
      .join(" / ");
  rows.forEach((table, i) => {
    const out = q(i ? "#lower-table" : "#upper-table");
    out.replaceChildren();
    for (const tr of table.tBodies[0].rows) {
      const [name, mine, other] = tr.cells;
      const pick = mine.querySelector("button");
      const line = pick || node("div", "", "sc-row locked");
      const score = mine.textContent;
      if (pick) pick.className = "sc-row";
      line.replaceChildren(
        node("span", name.textContent),
        node("span", score + " / " + other.textContent),
      );
      out.append(line);
    }
  });
  const dice = frame.querySelectorAll(".yt-die");
  for (const die of dice) {
    die.classList.add("die-btn");
    die.classList.toggle("held", die.getAttribute("aria-pressed") === "true");
  }
  q("#dice-row").replaceChildren(...dice);
  q("#rolls-left").textContent = data.info.split(" · ")[0];
  const roll = frame.querySelector(".yt-roll");
  if (roll) {
    roll.id = "roll-btn";
    roll.className = "btn primary";
    q("#roll-btn").replaceWith(roll);
  } else q("#roll-btn").remove();
  const help = frame.querySelector(".yt-controls small");
  if (help) work.append(help);
}
function board(work, grid, g, row) {
  const target = work.querySelector("#" + gridIds[g]);
  const cells = [...grid.children];
  const n = row.width;
  const columns = g === "backgammon" || g === "parcheesi" ? 12 : n;
  if (g === "parcheesi") {
    const squares = Array.from({ length: 68 }, (_, i) =>
      node("span", i + 1, "t-sq"),
    );
    row.cells.forEach((label, i) => {
      const pos = Number(label.split(" · ")[1]);
      if (pos >= 1 && pos <= 68) {
        const sq = squares[(pos - 1 + (i >= 4 ? 34 : 0)) % 68];
        if (!sq.classList.contains("occ")) sq.textContent = "";
        sq.classList.add("occ");
        sq.textContent += label[0];
      }
    });
    target.replaceChildren(...squares);
    const strip = node("div", "", "pawn-strip");
    strip.append(...cells);
    work.replaceChildren(target, strip);
    return;
  }
  target.replaceChildren(...cells);
  target.classList.add("table-grid");
  target.style.setProperty("--cols", columns);
  target.style.setProperty("--rows", Math.ceil(cells.length / columns));
  for (const [i, b] of cells.entries()) {
    const x = b.textContent;
    b.style.fontSize = "";
    const shade = b.classList.contains("shaded") ? "dark" : "light";
    if (g === "connect_four") {
      b.classList.add("c4-cell", x === "●" ? "p1" : x ? "p2" : "empty");
      b.textContent = "";
    } else if (g === "chess" || g === "checkers")
      b.classList.add(g === "chess" ? "sq" : "csq", shade);
    else if (g === "tictactoe") b.classList.add("ttt-cell");
    else if (g === "othello") b.classList.add("osq");
    else if (g === "go" || g === "gomoku")
      b.classList.add(g === "go" ? "go-pt" : "gom-pt");
    else if (g === "backgammon") {
      b.classList.add("bg-pt");
      b.style.order = i < 12 ? 24 - i : i - 12;
      b.replaceChildren(node("b", i + 1));
      const count = Number(x.split(/[●○]/)[1] || 0);
      for (let j = 0; j < Math.min(5, count); j++)
        b.append(
          node(
            "span",
            j === 4 && count > 5 ? count : "",
            x.includes("●") ? "bg-chk d" : "bg-chk l",
          ),
        );
    } else if (g === "mahjong_match" && !x) b.style.visibility = "hidden";
  }
  work.replaceChildren(target);
}
const slots = {
  blackjack: ["player-cards", "dealer-cards", ".bj-table"],
  dominoes: ["dom-hand", "dom-chain"],
  hearts: ["south-hand", "slot-N", ".compass-table"],
  spades: ["south-hand", "slot-N", ".compass-table"],
  uno: ["hand-cards", "discard-slot", ".table-zone"],
  liars_dice: ["my-cup", "ld-seats"],
  texas_holdem: ["hole-cards-row", "comm-row", ".poker-table"],
  rummikub: ["rk-hand", "meld-table"],
  mahjong: ["mjt-hand", "discard-river"],
  phase10: ["p10-hand", "p10-discard"],
  scrabble: ["rack-tiles"],
};
function deal(work, side, g, row) {
  const [handId, centreId, zone] = slots[g];
  const q = (id) => work.querySelector("#" + id);
  const hand = q(handId),
    centre = centreId && q(centreId);
  const racks = side.querySelectorAll(".piece-rack");
  const table = zone && work.querySelector(zone);
  hand.replaceChildren(...racks[racks.length - 1].children);
  hand.classList.add("piece-rack");
  const rival =
    "Opponent · " +
    row.remaining +
    (g === "liars_dice" ? " dice" : " remaining");
  if (centre) {
    centre.replaceChildren();
    if (racks.length > 1) centre.append(racks[0]);
    else if (g === "rummikub") centre.textContent = row.detail.split(" · ")[0];
    else if (g === "liars_dice") centre.textContent = rival;
    else centre.textContent = "–";
  }
  const set = (id, text) => {
    if (q(id)) q(id).textContent = text;
  };
  if (g === "blackjack") {
    set("bj-banner", row.info);
    set("player-label", "YOUR HAND");
  } else if (g === "uno") {
    set("opp-row", rival);
    set("active-color-badge", row.info.split(" · ")[1]);
    set("dir-badge", "2 PLAYERS");
    const draw = side.parentElement.nextElementSibling?.querySelector("button");
    const pile = table.querySelector(".uno-card.back");
    if (pile && draw?.textContent === "Draw and pass") {
      draw.className="btn live-draw";
      pile.replaceWith(draw);
    }
    else pile?.remove();
    for (const card of hand.children) card.classList.add("uno-card");
  } else if (g === "texas_holdem") {
    set("seats-strip", rival);
    set("street-badge", "COMMUNITY CARDS");
    set("pot-badge", row.info.split(" · ")[1]);
  } else if (g === "hearts" || g === "spades") {
    set("north-info", rival);
    set("score-strip", row.info.split(" · ")[0]);
    for (const id of ["west-seat", "east-seat", "slot-W", "slot-E"])
      q(id)?.remove();
    set("slot-S", "You");
    set("south-prompt", row.seat === row.turn ? "Your turn" : "Waiting");
    set("trump-status", row.detail);
  }
  if (table)
    table
      .querySelectorAll("button:not(.game-piece,.live-draw),input,select")
      .forEach((b) => b.remove());
  if (g !== "scrabble") work.replaceChildren(table || centre);
  if (!table?.contains(hand)) work.append(node("strong", "YOUR HAND"), hand);
  if (!table || g === "blackjack") work.append(node("small", rival));
}
export async function libraryBoard(
  root,
  row,
  opponent,
  back,
  refresh,
  messages,
) {
  const g = row.game_slug;
  const { rules, layout, css } = await source(g);
  const shell = layout.cloneNode(true);
  const q = (s) => shell.querySelector(s);
  const frame = root.firstElementChild,
    actions = frame.nextElementSibling;
  const turn =
    row.status === "completed"
      ? row.winner === -1
        ? "Draw"
        : row.seat === row.winner
          ? "You won"
          : "You lost"
      : row.turn === row.seat
        ? "Your turn"
        : "Waiting";
  const head = q(".topbar,.top-bar"),
    main = q(".main-body,.main-area");
  const work = q(".board-zone,.workspace"),
    rail = q(".left-rail"),
    hud = q(".right-hud");
  const badge = q("#mode-badge");
  if (badge) badge.textContent = turn;
  head.lastElementChild.replaceChildren(
    node("strong", opponent + (row.bot ? " · AI" : "")),
  );
  const title = node("div", turn, "hud-card inverted table-side");
  title.setAttribute("role", "status");
  rail.replaceChildren(
    control("Back to matches", back, "btn rail-btn"),
    control("Refresh", refresh, "btn rail-btn"),
  );
  if (!row.bot) rail.append(control("Messages", messages, "btn rail-btn"));

  if (rules) {
    const details = node("details");
    details.append(node("summary", "Rules"), node("p", rules));
    rail.append(details);
  }
  const status = node("div", "", "match-stats");
  status.append(title, node("p", row.info, "hud-card"));
  if (row.detail && g !== "yahtzee")
    status.append(node("p", row.detail, "hud-card"));
  if (hud) hud.replaceChildren(status);
  if (g === "yahtzee") scorecard(work, frame, row);
  else {
    const side = frame.querySelector(".table-side");
    if (row.hand) deal(work, side, g, row);
    if (row.cells?.length) {
      const rack = g === "scrabble" ? work.querySelector("#rack-tiles") : null;
      board(work, frame.querySelector(".table-grid"), g, row);
      if (rack) work.append(rack);
    }
    if (!hud) work.prepend(status);
    if (actions.childElementCount) {
      for (const b of actions.querySelectorAll("button"))
        b.classList.add("btn");
      (hud || work).append(actions);
    }
  }
  main.replaceChildren(rail, work, ...(hud ? [hud] : []));
  shell.replaceChildren(head, main);
  shell.dataset.game = g;
  shell.classList.add("table-frame");
  shell.dataset.version = row.version;
  const host = node("div", "", "library-game");
  const shadow = host.attachShadow({ mode: "open" });
  shadow.append(node("style", css + "\n" + onlineStyles), shell);
  root.replaceChildren(host);
}
const onlineStyles = `
:host { display:block; color:#111; font:600 15px/1.35 system-ui; container-type:inline-size }
[hidden]{display:none!important}
#viewport-wrap,#amuslate-viewport {display:flex; flex-direction:column; width:100%; height:auto; min-height:min(65dvh,640px); overflow:visible; transform:none }
.topbar,.top-bar {flex-wrap:wrap; min-height:48px; height:auto; padding:8px; font-size:15px; gap:6px}
.top-left,.tb-group{flex-wrap:wrap}
#mode-badge {font-size:13px}
.main-area,.main-body {display:flex; align-items:stretch; height:auto; overflow:visible; flex:1}
.left-rail,.right-hud{width:16%; min-width:124px; display:flex; flex-direction:column; justify-content:flex-start; padding:8px; gap:9px; overflow:auto}
.right-hud{width:22%; min-width:156px}
.left-rail button,.table-actions button,#roll-btn {height:auto; min-height:44px; padding:6px; white-space:normal; text-transform:uppercase; font:800 13px system-ui}
button:enabled,summary{cursor:pointer}
button:focus-visible,summary:focus-visible {outline:3px dashed #555; outline-offset:-4px}
button:disabled {opacity:1; cursor:default}
.board-zone,.workspace {display:flex; flex:1; flex-direction:column; min-width:0; height:auto; padding:10px; gap:10px; overflow:visible; align-items:stretch; justify-content:center; container-type:inline-size}
.match-stats,.table-actions,.piece-choices {display:flex; flex-wrap:wrap; gap:6px; justify-content:center; align-items:center}
.right-hud .match-stats {display:grid; overflow-wrap:anywhere; justify-content:stretch}
.hud-card {padding:7px; font:650 14px/1.4 system-ui; text-align:center; border:1px solid}
.inverted{background:#111;color:#fff}
.table-actions input {font:inherit; user-select:text; width:100%; min-height:44px; padding:6px}
.table-grid {display:grid!important; width:min(100%,74dvh)!important; height:auto!important; aspect-ratio:var(--cols)/var(--rows); max-width:none; max-height:none; margin:auto; grid-template-columns:repeat(var(--cols),minmax(0,1fr))!important; grid-template-rows:repeat(var(--rows),minmax(0,1fr))!important; flex:none; background:#fff; border:2px solid; padding:0; gap:0; position:relative}
.table-grid .table-cell {display:flex; justify-content:center; align-items:center; min-width:0; min-height:0; height:100%; width:100%; border:1px solid #999; background:white; color:black; font:700 min(45dvh / var(--cols),65cqw / var(--cols)) system-ui; overflow:hidden; position:relative; inset:auto; transform:none; padding:0 }
.table-grid .shaded,.table-grid .p2{background:#ccc}
.table-grid .target{box-shadow:inset 0 0 0 3px #555}
.table-grid .picked,.table-grid .p1 {background:#111; color:white}
.table-grid .c4-cell{border:2px solid #111}
.table-grid.c4-board{padding:4px;gap:4px;background:#ddd}
.table-grid .bg-pt{flex-direction:column;font-size:12px}
.table-grid .bg-chk{width:min(80%,26px); height:auto; aspect-ratio:1}
[data-game=backgammon] .table-grid{aspect-ratio:1.35}
:is([data-game=scrabble],[data-game=snakes_and_ladders],[data-game=parcheesi],[data-game=mahjong_match]) .table-grid .table-cell {font-size:clamp(9px,2cqw,15px);overflow-wrap:anywhere}
.score-cols{overflow:visible}
.sc-table{font-size:clamp(12px,2cqw,17px)}
.sc-row,button.sc-row {padding:6px; min-height:44px; align-items:center; gap:6px}
button.sc-row:hover{background:#ddd}
#ai-score{text-align:center}
.dice-tray {height:auto;flex-wrap:wrap;gap:10px}
#dice-row{width:min(100%,420px);gap:4px!important}
button.die-btn{height:auto;width:19%;font-size:13px;padding:3px;gap:4px}
.die-btn>span{display:grid;grid-template:repeat(3,1fr)/repeat(3,1fr);place-items:center;aspect-ratio:1;width:100%;font-size:20px}
.die-btn>span:not(:has(i)){display:flex;align-items:center;justify-content:center}
.die-btn i{width:72%;aspect-ratio:1;border-radius:50%;background:currentColor}
.piece-rack {display:flex; flex-wrap:wrap;justify-content:center;align-items:center;gap:6px;overflow:visible;min-height:54px;height:auto}
.game-piece {display:flex;flex-direction:column;justify-content:center;align-items:center;min-width:42px;min-height:56px;padding:4px;border:1px solid #777;color:black;background:white;border-radius:5px;font:700 18px/1.1 system-ui}
.game-piece span{font-size:25px}
button.game-piece{border:2px solid #111;box-shadow:0 3px #111}
button.game-piece:hover{background:#111;color:white}
.bj-table,.poker-table,.compass-table,.table-zone,.dom-chain,.meld-table,.river-box {flex:none; height:auto; min-height:144px; padding:10px; overflow:visible}
.north-bar,.mid-compass,.center-piles,.board-center,.bj-zone {display:flex; flex-wrap:wrap; justify-content:center; align-items:center;gap:8px;height:auto}
.trick-slot{width:auto;min-width:48px}
.compass-table{grid-template-rows:auto auto auto;gap:10px}
.trick-well{display:flex;justify-content:center;align-items:center;height:auto;min-height:100px;width:100%}
.trick-well>div{flex-direction:row!important;align-items:center}
.south-tray{height:auto;gap:8px}
.south-tray .fan-row{height:auto;min-height:60px;padding-bottom:4px}
.pawn-strip{display:grid;grid-template-columns:repeat(4,1fr);gap:4px}
.pawn-strip button{min-height:42px;color:#111;background:white;border:1px solid;font-weight:700}
button:disabled{color:#222}
.t-sq{height:auto;min-height:26px;font-size:12px}
.table-grid.track-grid{aspect-ratio:2;grid-template-columns:repeat(12,minmax(0,1fr))!important;grid-template-rows:repeat(6,1fr)!important}
.game-piece.uno-card {position:static;transform:none}
details[open] p{font-size:13px;line-height:1.45;overflow-wrap:anywhere}
@media(max-width:760px){
  .main-area,.main-body{flex-direction:column}
  .left-rail,.right-hud{width:100%;border:0;flex-direction:row;flex-wrap:wrap;justify-content:center}
  .left-rail button,.left-rail .btn{width:auto;min-width:0;flex:1;font-size:11px}
  .right-hud .match-stats{display:flex}
  .board-zone,.workspace{padding:6px}
  .sc-row,button.sc-row{padding:4px;min-height:44px}
  .game-piece{min-width:36px;min-height:50px}
  .dice-tray>div:last-child{flex-direction:row!important;align-items:center!important;justify-content:space-between;width:100%}
  .topbar,.top-bar{justify-content:center}
}
@media(max-width:480px){.score-cols{grid-template-columns:1fr}.sc-row{font-size:14px}.dice-tray{order:-1}.left-rail details{width:100%}}
`;
