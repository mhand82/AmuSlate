import { range, shuffle, sum, counts, remove, result } from "./common.mjs";
const suits = "♣♦♥♠",
  ranks = "23456789TJQKA",
  colors = "RGBY";
const rank = (x) => ranks.indexOf(x[0]);
const pack = () =>
  shuffle([...suits].flatMap((s) => [...ranks].map((r) => r + s)));
function value(h) {
  let n = sum(h.map((x) => Math.min(rank(x) + 2, 10) - (x[0] === "A" ? 9 : 0)));
  return n <= 11 && h.some((x) => x[0] === "A") ? n + 10 : n;
}
function poker(h) {
  if (h.length > 5)
    return Math.max(...h.map((_, i) => poker(h.filter((_, j) => j !== i))));
  const m = counts(h.map(rank)),
    a = [...m.keys()].sort((i, j) => m.get(j) - m.get(i) || j - i);
  const flush = h.every((x) => x[1] === h[0][1]);
  if (a.join() === "12,3,2,1,0") a.push(a.shift());
  const straight =
    a.length === 5 && (a[0] - a[4] === 4 || (a[4] === 12 && a[0] === 3));
  const kind =
    straight && flush
      ? 8
      : m.get(a[0]) === 4
        ? 7
        : m.size === 2
          ? 6
          : flush
            ? 5
            : straight
              ? 4
              : m.get(a[0]) === 3
                ? 3
                : m.size === 3
                  ? 2
                  : m.size === 4
                    ? 1
                    : 0;
  return kind * 14 ** 5 + sum(a.map((x, i) => x * 14 ** (4 - i)));
}
export function cardStart(g) {
  let deck = pack(),
    s = { deck, hands: [[], []], score: [0, 0], pile: [] },
    n = 2;
  switch (g) {
    case "blackjack":
      s.dealer = deck.splice(0, 2);
      break;
    case "texas_holdem":
      s.bet = [1, 1];
      s.acted = false;
      break;
    case "spades":
    case "hearts":
      n = 13;
      s.bids = [];
      s.table = [];
      s.tricks = [0, 0];
      break;
    case "dominoes":
      n = 7;
      s.deck = shuffle(
        range(7).flatMap((i) => range(i + 1).map((j) => "" + i + j)),
      );
      break;
    case "uno": {
      n = 7;
      s.deck = shuffle(
        [...colors].flatMap((c) =>
          [..."0123456789123456789SSRRDD"]
            .map((x) => c + x)
            .concat(["Wild", "+4"]),
        ),
      );
      const first = s.deck.find(
        (x) => /\d/.test(x[1]) && colors.includes(x[0]),
      );
      remove(s.deck, first);
      s.pile = [first];
      s.color = first[0];
      break;
    }
    default:
      return;
  }
  s.hands = s.hands.map(() => s.deck.splice(0, n));
  return s;
}
export function cards(s, v, add) {
  const { turn: t, game_slug: g, hands, deck, pile, score } = s,
    u = 1 - t,
    h = hands[t];
  v.info = "Scores " + score.join(" / ");
  if (g === "blackjack") {
    const finish = () => {
      if (t === 0) return;
      while (value(s.dealer) < 17) s.dealer.push(deck.pop());
      const d = value(s.dealer);
      s.score = hands.map((hand) => {
        let x = value(hand);
        return x > 21 ? -1 : x === d ? 0 : x > d || d > 21 ? 1 : -1;
      });
      result(s, ...s.score);
    };
    v.info =
      "Dealer " +
      (s.winner != null ? s.dealer.join(" ") : s.dealer[0] + " ?") +
      " · Your total " +
      value(hands[v.seat]);
    if (s.winner != null)
      v.detail =
        hands.map((a) => a.join(" ")).join(" / ") +
        " · Results " +
        score.join(" / ");
    if (value(h) < 21)
      add("Hit", () => {
        h.push(deck.pop());
        if (value(h) < 21) s.turn = t;
        else finish();
      });
    add("Stand", finish);
  } else if (g === "texas_holdem") {
    const due = s.bet[u] - s.bet[t];
    v.info =
      "Board " +
      (pile.join(" ") || "Preflop") +
      " · Stakes " +
      s.bet.join(" / ");
    if (s.show) v.detail = hands.map((a) => a.join(" ")).join(" / ");
    add("Fold", () => (s.winner = u));
    if (due === 0)
      add("Bet 1", () => {
        s.bet[t]++;
        s.acted = true;
      });
    if (due && (s.raises || 0) < 3)
      add("Raise 1", () => {
        s.bet[t] += due + 1;
        s.raises = (s.raises || 0) + 1;
      });
    add(due ? "Call" : "Check", () => {
      s.bet[t] += due;
      if (!s.acted) {
        s.acted = true;
        return;
      }
      if (pile.length === 5) {
        s.show = true;
        result(s, ...hands.map((a) => poker(a.concat(pile))));
        return;
      }
      pile.push(...deck.splice(0, pile.length ? 1 : 3));
      s.raises = 0;
      s.turn = 1;
      s.acted = false;
    });
  } else if (g === "dominoes") {
    v.info =
      "Stock " + deck.length + " · Chain " + (pile.join(" · ") || "Open");
    let legal = false;
    for (let x of h)
      for (let y of new Set([x, [...x].reverse().join("")]))
        for (let left of [true, false]) {
          if (
            pile.length
              ? left
                ? y[1] !== pile[0][0]
                : y[0] !== pile.at(-1)[1]
              : left || x !== y
          )
            continue;
          legal = true;
          add(x + " " + (left ? "left" : "right"), () => {
            remove(h, x);
            if (left) pile.unshift(y);
            else pile.push(y);
            s.pass = false;
            if (!h.length) s.winner = t;
          });
        }
    if (!legal && deck.length)
      add("Draw", () => {
        h.push(deck.pop());
        s.turn = t;
      });
    if (!legal && !deck.length)
      add("Pass", () => {
        if (s.pass)
          result(s, ...hands.map((a) => -sum([...a.join("")].map(Number))));
        s.pass = true;
      });
  } else if (g === "uno") {
    const top = pile.at(-1);
    v.info = "Top " + top + " · Color " + s.color + " · Stock " + deck.length;
    v.detail =
      "R red · G green · B blue · Y yellow · S skip · D draw two · Reverse skips";
    const draw = (a) => {
      if (!deck.length) deck.push(...shuffle(pile.splice(0, pile.length - 1)));
      if (deck.length) a.push(deck.pop());
    };
    for (let x of new Set(h)) {
      const wild = x === "Wild" || x === "+4";
      if (
        (!wild && x[0] !== s.color && (top === "+4" || x[1] !== top[1])) ||
        (x === "+4" && h.some((y) => y[0] === s.color))
      )
        continue;
      for (let c of wild ? colors : [x[0]])
        add(x + (wild ? " " + c : ""), () => {
          remove(h, x);
          pile.push(x);
          s.color = c;
          s.pass = false;
          if ("SRD".includes(x[1]) || x === "+4") s.turn = t;
          for (let i = 0; i < (x === "+4" ? 4 : x[1] === "D" ? 2 : 0); i++)
            draw(hands[u]);
          if (!h.length) s.winner = t;
        });
    }
    add("Draw and pass", () => {
      let n = h.length;
      draw(h);
      if (n === h.length && s.pass) s.winner = -1;
      s.pass = h.length === n;
    });
  } else {
    const sp = g === "spades",
      trump = sp ? "♠" : "♥";
    v.info +=
      (sp ? " · Bids " + s.bids.join("/") : "") +
      " · Tricks " +
      s.tricks.join("/") +
      " · Lead " +
      (s.table[0] || "–");
    v.detail = s.last || "Follow suit when possible";
    if (sp && s.bids.length < 2) {
      for (let i = 0; i <= 13; i++) add("Bid " + i, () => s.bids.push(i));
      return;
    }
    const lead = s.table[0];
    for (let x of h) {
      if (
        (lead && lead[1] !== x[1] && h.some((y) => y[1] === lead[1])) ||
        (!lead && !s.broken && x[1] === trump && h.some((y) => y[1] !== trump))
      )
        continue;
      add(x, () => {
        remove(h, x);
        if (x[1] === trump) s.broken = true;
        if (!lead) {
          s.table.push(x);
          return;
        }
        const w = (
          lead[1] === x[1] ? rank(x) > rank(lead) : sp && x[1] === trump
        )
          ? t
          : u;
        s.turn = w;
        s.tricks[w]++;
        s.last = lead + " " + x + " · Player " + (w + 1) + " took the trick";
        s.table = [];
        if (!sp)
          score[w] += sum(
            [x, lead].map((y) => (y === "Q♠" ? 13 : +(y[1] === "♥"))),
          );
        if (!h.length) {
          if (sp)
            s.score = s.bids.map((b, i) =>
              b === 0
                ? s.tricks[i]
                  ? -100
                  : 100
                : s.tricks[i] >= b
                  ? 9 * b + s.tricks[i]
                  : -10 * b,
            );
          result(s, ...s.score.map((x) => (sp ? x : -x)));
        }
      });
    }
  }
}
