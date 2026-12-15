import { project, move } from "./engine.mjs";
import { random } from "./common.mjs";
import { phases, matches } from "./tiles.mjs";

// The bot chooses from its own projection. The same rules validate both seats.
function groups(hand, goals, phase) {
  if (!goals.length) return [];
  const [goal, ...rest] = goals;
  const n = Number(goal.slice(1));
  const candidates = hand.filter((x) => x !== "Skip");
  for (const x of candidates) {
    const pool = candidates.filter(
      (y) =>
        y === "*" ||
        (goal[0] === "C"
          ? y[0] === x[0]
          : goal[0] === "S"
            ? y.slice(1) === x.slice(1)
            : phase || y[0] === x[0]),
    );
    if (goal[0] === "R")
      pool.sort((a, b) => Number(a.slice(1)) - Number(b.slice(1)));
    const group = [];
    for (const y of pool) {
      if (
        y !== "*" &&
        goal[0] === "R" &&
        (Number(y.slice(1)) < Number(x.slice(1)) ||
          group.some((z) => z.slice(1) === y.slice(1)))
      )
        continue;
      if (!phase && group.includes(y) && y !== "*") continue;
      group.push(y);
      if (group.length === n) break;
    }
    if (group.length !== n || !matches(group, goal[0], phase)) continue;
    if (!phase && group.reduce((sum, y) => sum + Number(y.slice(1)), 0) < 30)
      continue;
    const left = hand.slice();
    for (const y of group) left.splice(left.indexOf(y), 1);
    const tail = groups(left, rest, phase);
    if (tail) return [group.join(" "), ...tail];
  }
}
function wordMove(s, hand) {
  // Try short crosses on occupied squares. Bound work per request.
  let tries = 0;
  const anchors = s.board[112]
    ? s.board.flatMap((v, i) => (v ? [i] : []))
    : [112];
  for (const i of anchors)
    for (const d of [1, 15])
      for (const delta of [0, -d]) {
        const j = i + delta;
        if (j < 0 || j + d >= 225 || (d === 1 && j % 15 === 14)) continue;
        for (const a of s.board[j] ? [s.board[j].toUpperCase()] : hand)
          for (const b of s.board[j + d]
            ? [s.board[j + d].toUpperCase()]
            : hand) {
            if (++tries > 80) return;
            const input =
              String.fromCharCode(65 + (j % 15)) +
              (1 + Math.floor(j / 15)) +
              (d === 1 ? " H " : " V ") +
              a +
              b;
            try {
              return move(s, 1, "Play word", input);
            } catch {
              /* invalid cross */
            }
          }
      }
}
function step(s) {
  const v = project(s, 1),
    g = v.game_slug,
    ids = v.actions.map((a) => a.id);
  const legal = v.actions.filter((a) => !a.hint).map((a) => a.id);
  const pick = (arr) => arr[random(arr.length)];
  if (!legal.length) throw Error("No automatic move for " + g);
  let id = pick(legal);
  if (g === "scrabble") return wordMove(s, v.hand) || move(s, 1, "Pass");
  if (ids.includes("Lay phase") || ids.includes("Meld")) {
    const phase = g === "phase10";
    const set = phase
      ? groups(v.hand, phases[s.score[1]].split(" "), true)
      : groups(v.hand, ["S3"], false) || groups(v.hand, ["R3"], false);
    if (set) return move(s, 1, phase ? "Lay phase" : "Meld", set.join(" / "));
  }
  if (g === "yahtzee")
    id =
      ids
        .filter((x) => x.includes(" +"))
        .sort((a, b) => Number(b.split("+")[1]) - Number(a.split("+")[1]))[0] ||
      "Roll";
  if (g === "blackjack")
    id = Number(v.info.split("total ")[1]) < 17 ? "Hit" : "Stand";
  if (g === "texas_holdem") id = ids.includes("Call") ? "Call" : "Check";
  if (g === "liars_dice")
    id =
      ids.includes("Challenge") && (ids.length < 50 || random(4) === 0)
        ? "Challenge"
        : ids.find((x) => x !== "Challenge") || "Challenge";
  if (g === "uno" && ids.length > 1)
    id = pick(ids.filter((x) => x !== "Draw and pass"));
  if (g === "spades" && ids.includes("Bid 3")) id = "Bid 3";
  if (g === "go" && s.pass) id = "Pass";
  if (["connect_four", "tictactoe"].includes(g)) {
    const wins = ids.find((x) => move(s, 1, x).winner === 1);
    const block = ids.find((x) => move({ ...s, turn: 0 }, 0, x).winner === 0);
    id = wins || block || id;
  }
  id =
    ids.find((x) => /^(Win on discard|Declare win|Add |Finish turn)/.test(x)) ||
    id;
  return move(s, 1, id);
}
export function botTurn(state) {
  // Repeated rolls and extra moves are part of one atomic human/bot turn.
  for (let n = 0; state.winner === null && state.turn === 1; n++) {
    if (n >= 128) throw Error("Bot turn too long");
    state = step(state);
  }
  return state;
}
