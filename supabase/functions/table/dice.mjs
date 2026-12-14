import { range, die, remove, counts, sum, result } from "./common.mjs";
const jumps = {
  4: 14,
  9: 31,
  20: 38,
  28: 84,
  40: 59,
  51: 67,
  63: 81,
  71: 91,
  17: 7,
  54: 34,
  62: 19,
  64: 60,
  87: 24,
  93: 73,
  95: 75,
  99: 78,
};
const roll = (n) => range(n).map(die);
export function diceStart(g) {
  switch (g) {
    case "snakes_and_ladders":
      return { pos: [0, 0] };
    case "parcheesi":
      return {
        pawns: [
          [0, 0, 0, 0],
          [0, 0, 0, 0],
        ],
        dice: [],
      };
    case "liars_dice":
      return { hands: [roll(5), roll(5)], bid: 0 };
    case "yahtzee":
      return { cards: [{}, {}], dice: [], held: [], rolls: 0, bonus: [0, 0] };
    case "backgammon": {
      const b = Array(24).fill(0);
      for (const [i, k] of [
        [0, 2],
        [11, 5],
        [16, 3],
        [18, 5],
      ]) {
        b[i] = k;
        b[23 - i] = -k;
      }
      return { points: b, bar: [0, 0], off: [0, 0], dice: [] };
    }
  }
}
// Enumerate continuations to enforce maximum dice usage and the higher die.
function routes(b, bar, dice) {
  const paths = [];
  for (let d of new Set(dice)) {
    const rest = dice.slice();
    remove(rest, d);
    for (let i of bar ? [-1] : range(24).filter((i) => b[i] > 0)) {
      let j = i + d;
      if (
        b[j] < -1 ||
        (j >= 24 &&
          (i < 18 ||
            b.slice(0, 18).some((x) => x > 0) ||
            (j > 24 && b.slice(0, i).some((x) => x > 0))))
      )
        continue;
      let next = b.slice();
      if (i >= 0) next[i]--;
      if (j < 24) next[j] = Math.max(0, next[j]) + 1;
      paths.push({
        i,
        j,
        d,
        len: 1 + (routes(next, bar - +(i === -1), rest)[0]?.len || 0),
      });
    }
  }
  const best = Math.max(...paths.map((x) => x.len));
  return paths.filter(
    (x) =>
      x.len === best &&
      (best !== 1 || x.d === Math.max(...paths.map((y) => y.d))),
  );
}
const cats = [
  "Ones",
  "Twos",
  "Threes",
  "Fours",
  "Fives",
  "Sixes",
  "Three alike",
  "Four alike",
  "Full house",
  "Small straight",
  "Large straight",
  "Yahtzee",
  "Chance",
];
function total(c) {
  return (
    sum(Object.values(c)) +
    (sum(cats.slice(0, 6).map((k) => c[k] || 0)) >= 63 ? 35 : 0)
  );
}
export function dice(s, v, add) {
  const { turn: t, game_slug: g, dice: a } = s,
    u = 1 - t;
  const stay = () => (s.turn = t);
  if (g === "snakes_and_ladders") {
    v.width = 10;
    v.cells = range(100).map((i) => {
      let x =
        100 -
        10 * Math.floor(i / 10) -
        (Math.floor(i / 10) % 2 ? 9 - (i % 10) : i % 10);
      return (
        (x === s.pos[0] ? "●" : "") +
        (x === s.pos[1] ? "○" : "") +
        x +
        (jumps[x] ? "→" + jumps[x] : "")
      );
    });
    v.info = "● / ○ · " + s.pos.join(" / ") + " · Last roll " + (s.roll || "–");
    add("Roll", () => {
      let x = s.pos[t] + (s.roll = die());
      if (x <= 100) s.pos[t] = jumps[x] || x;
      if (x === 100) s.winner = t;
    });
  } else if (g === "liars_dice") {
    const n = sum(s.hands.map((h) => h.length));
    v.info =
      "Dice " +
      s.hands.map((h) => h.length).join(" / ") +
      " · " +
      (s.bid
        ? "Bid " + Math.ceil(s.bid / 6) + " × " + (((s.bid - 1) % 6) + 1)
        : s.last || "Open the bidding");
    if (s.bid)
      add("Challenge", () => {
        const f = ((s.bid - 1) % 6) + 1,
          amount = s.hands.flat().filter((x) => x === f).length;
        let loser = amount >= Math.ceil(s.bid / 6) ? t : u;
        s.last =
          "Found " +
          amount +
          " × " +
          f +
          " · Player " +
          (loser + 1) +
          " lost a die";
        s.hands[loser].pop();
        s.hands = s.hands.map((h) => roll(h.length));
        s.bid = 0;
        s.turn = loser;
        if (!s.hands[loser].length) s.winner = 1 - loser;
      });
    for (let i = s.bid + 1; i <= 6 * n; i++)
      add(Math.ceil(i / 6) + " × " + (((i - 1) % 6) + 1), () => (s.bid = i));
  } else if (g === "yahtzee") {
    const card = s.cards[t],
      freq = counts(a),
      m = Math.max(...freq.values()),
      str = [...freq.keys()].sort().join("");
    v.info =
      "Roll " +
      s.rolls +
      "/3 · Scores " +
      s.cards.map((c, i) => total(c) + s.bonus[i]).join(" / ");
    v.width = 5;
    v.cells = a.map((d, i) => (s.held.includes(i) ? "[" + d + "]" : String(d)));
    v.detail = cats
      .map((k) => k + " " + s.cards.map((c) => c[k] ?? "–").join("/"))
      .join(" · ");
    if (s.rolls < 3) {
      add("Roll", () => {
        s.dice = roll(5).map((x, i) => (s.held.includes(i) ? a[i] : x));
        s.rolls++;
        stay();
      });
      a.forEach((_, i) =>
        add(
          "Hold " + (i + 1),
          () => {
            stay();
            if (s.held.includes(i)) remove(s.held, i);
            else s.held.push(i);
          },
          [i],
        ),
      );
    }
    if (!a.length) return;
    const scores = [
      ...range(6).map((i) => (i + 1) * (freq.get(i + 1) || 0)),
      m >= 3 ? sum(a) : 0,
      m >= 4 ? sum(a) : 0,
      m === 3 && freq.size === 2 ? 25 : 0,
      /1234|2345|3456/.test(str) ? 30 : 0,
      /12345|23456/.test(str) ? 40 : 0,
      m === 5 ? 50 : 0,
      sum(a),
    ];
    cats.forEach((k, i) => {
      if (!(k in card))
        add(k + " +" + scores[i], () => {
          if (card.Yahtzee === 50 && m === 5) s.bonus[t] += 100;
          card[k] = scores[i];
          s.dice = [];
          s.rolls = 0;
          s.held = [];
          if (s.cards.every((c) => Object.keys(c).length === 13))
            result(s, ...s.cards.map((c, j) => total(c) + s.bonus[j]));
        });
    });
  } else {
    v.info = "Dice " + (a.join(" · ") || "–");
    if (!a.length)
      add("Roll", () => {
        stay();
        s.dice = roll(2);
        s.double = s.dice[0] === s.dice[1];
        if (s.double && g === "backgammon") s.dice.push(...s.dice);
      });
    let legal = false;
    if (g === "backgammon") {
      let sign = t ? -1 : 1,
        idx = (i) => (t ? 23 - i : i);
      v.width = 6;
      v.cells = s.points.map(
        (x, i) => i + 1 + " " + (x ? (x > 0 ? "●" : "○") + Math.abs(x) : ""),
      );
      v.info += " · Bar " + s.bar.join("/") + " · Off " + s.off.join("/");
      v.detail = "● moves toward 24 · ○ toward 1";
      for (let { i, j, d } of routes(
        range(24).map((k) => sign * s.points[idx(k)]),
        s.bar[t],
        a,
      )) {
        legal = true;
        add(
          (i < 0 ? "Bar" : idx(i) + 1) +
            " → " +
            (j >= 24 ? "Off" : idx(j) + 1) +
            " (" +
            d +
            ")",
          () => {
            if (i < 0) s.bar[t]--;
            else s.points[idx(i)] -= sign;
            if (j >= 24) {
              if (++s.off[t] === 15) s.winner = t;
            } else {
              if (s.points[idx(j)] === -sign) {
                s.bar[u]++;
                s.points[idx(j)] = 0;
              }
              s.points[idx(j)] += sign;
            }
            remove(a, d);
            if (a.length) stay();
          },
        );
      }
    } else {
      v.width = 4;
      v.cells = s.pawns.flatMap((ps, k) =>
        ps.map(
          (x, i) =>
            (k ? "○" : "●") +
            (i + 1) +
            " · " +
            (x === 75 ? "Home" : x || "Base"),
        ),
      );
      v.detail =
        "Enter on 5 · Opposite starts · Exact home at 75 · Doubles roll again";
      for (const d of new Set(a.length ? [...a, sum(a)] : []))
        s.pawns[t].forEach((x, i) => {
          const j = x ? x + d : 1,
            op = ((j + 33) % 68) + 1;
          if (
            (!x && d !== 5) ||
            j > 75 ||
            (j !== 75 && s.pawns[t].filter((y) => y === j).length >= 2) ||
            (j <= 68 && s.pawns[u].filter((y) => y === op).length > 1)
          )
            return;
          legal = true;
          add("Pawn " + (i + 1) + " → " + j + " (" + d + ")", () => {
            s.pawns[t][i] = j;
            if (j <= 68 && s.pawns[u].includes(op))
              s.pawns[u][s.pawns[u].indexOf(op)] = 0;
            if (a.includes(d)) remove(a, d);
            else a.length = 0;
            if (a.length || s.double) stay();
            if (s.pawns[t].every((y) => y === 75)) s.winner = t;
          });
        });
    }
    if (a.length && !legal) add("Pass", () => (s.dice = []));
  }
}
