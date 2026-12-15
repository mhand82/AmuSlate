import { check, range, shuffle, sum, remove, result } from "./common.mjs";
import words from "an-array-of-english-words" with { type: "json" };
const lexicon = new Set(words);
const suits = (colors, n) =>
  [...colors].flatMap((c) => range(n).map((i) => c + (i + 1)));
const tiles = suits("BCD", 9).concat(suits("H", 7));
export const phases = [
  "S3 S3",
  "S3 R4",
  "S4 R4",
  "R7",
  "R8",
  "R9",
  "S4 S4",
  "C7",
  "S5 S2",
  "S5 S3",
];
const letters =
  "AAAAAAAAABBCCDDDDEEEEEEEEEEEEFFGGGHHIIIIIIIIIJKLLLLMMNNNNNNOOOOOOOOPPQRRRRRRSSSSTTTTTTUUUUVVWWXYYZ??";
export function tileStart(g) {
  let deck,
    n,
    s = { pile: [], melds: [], score: [0, 0] };
  if (g === "mahjong_match")
    return { ...s, tiles: shuffle([...tiles, ...tiles]) };
  if (g === "mahjong") {
    deck = Array(4).fill(tiles).flat();
    n = 13;
  } else if (g === "scrabble") {
    deck = [...letters];
    n = 7;
    s.board = Array(225).fill("");
  } else if (g === "phase10") {
    deck = [
      ...suits("RGBY", 12),
      ...suits("RGBY", 12),
      ...Array(8).fill("*"),
      ...Array(4).fill("Skip"),
    ];
    n = 10;
  } else if (g === "rummikub") {
    deck = [...suits("RGBY", 13), ...suits("RGBY", 13), "*", "*"];
    n = 14;
    s.open = [false, false];
  } else return;
  shuffle(deck);
  s.deck = deck;
  s.hands = [deck.splice(0, n), deck.splice(0, n)];
  if (g === "phase10") {
    s.pile.push(deck.pop());
    s.laid = [false, false];
  }
  return s;
}
function complete(a, pair = true) {
  if (!a.length) return !pair;
  const x = a[0],
    i = tiles.indexOf(x);
  for (const group of [
    [x, x, x],
    ...(pair ? [[x, x]] : []),
    ...(i < 27 && i % 9 < 7 ? [tiles.slice(i, i + 3)] : []),
  ]) {
    let copy = a.slice();
    if (
      group.every((y) => {
        if (!copy.includes(y)) return false;
        remove(copy, y);
        return true;
      }) &&
      complete(copy, pair && group.length !== 2)
    )
      return true;
  }
  return false;
}
export function matches(a, type, phase) {
  const plain = a.filter((x) => x !== "*"),
    nums = plain.map((x) => +x.slice(1)),
    colors = new Set(plain.map((x) => x[0]));
  if (!plain.length || a.includes("Skip")) return false;
  if (type === "C") return colors.size === 1;
  if (type === "S")
    return (
      new Set(nums).size === 1 &&
      (phase || (colors.size === plain.length && a.length <= 4))
    );
  return (
    (phase || colors.size === 1) &&
    new Set(nums).size === nums.length &&
    Math.max(...nums) - Math.min(...nums) < a.length &&
    a.length <= (phase ? 12 : 13)
  );
}
function premium(i) {
  const r = Math.floor(i / 15),
    c = i % 15;
  if (i === 112) return "DW";
  if (r % 7 === 0 && c % 7 === 0) return "TW";
  if (r === c || r + c === 14) {
    if ([5, 9].includes(r)) return "TL";
    if (r < 5 || r > 9) return "DW";
  }
  return (r % 14 === 0 && [3, 11].includes(c)) ||
    (c % 14 === 0 && [3, 11].includes(r))
    ? "DL"
    : "";
}
const points = (x) =>
  [
    1, 3, 3, 2, 1, 4, 2, 4, 1, 8, 5, 1, 3, 1, 1, 3, 10, 1, 1, 1, 1, 4, 4, 8, 4,
    10,
  ][x.charCodeAt(0) - 65] || 0;
function wordGame(s, v, add) {
  const { board: b, turn: t, score, deck } = s,
    h = s.hands[t];
  v.width = 15;
  v.cells = b.map((x, i) => x || premium(i));
  v.detail =
    "Start, direction and word. A1 is top left. Lowercase uses a blank.";
  const end = () => {
    const left = s.hands.map((a) => sum(a.map(points)));
    left.forEach((x, k) => (score[k] -= x));
    if (!h.length) score[t] += left[1 - t];
    result(s, ...score);
  };
  add("Pass", () => {
    s.passes = (s.passes || 0) + 1;
    if (s.passes >= 6) end();
  });
  if (deck.length >= 7)
    add(
      "Exchange",
      (input) => {
        check(/^[A-Z?]{1,7}$/.test(input));
        for (const x of input) remove(h, x);
        h.push(...deck.splice(0, input.length));
        deck.push(...input);
        shuffle(deck);
        s.passes = (s.passes || 0) + 1;
        if (s.passes >= 6) end();
      },
      [],
      "Tiles to exchange, e.g. AE",
    );
  add(
    "Play word",
    (input) => {
      const m = /^([A-O])(1[0-5]|[1-9]) ([HV]) ([a-zA-Z]{1,15})$/.exec(input);
      check(m);
      let start = (+m[2] - 1) * 15 + m[1].charCodeAt(0) - 65,
        d = m[3] === "H" ? 1 : 15,
        fresh = [],
        linked = false;
      const next = (i, k) =>
        i + k < 0 ||
        i + k >= 225 ||
        (Math.abs(k) === 1 && Math.floor(i / 15) !== Math.floor((i + k) / 15))
          ? -1
          : i + k;
      let j = start;
      for (let x of m[4]) {
        check(j >= 0);
        if (b[j]) {
          check(b[j].toUpperCase() === x.toUpperCase());
          linked = true;
        } else {
          remove(h, x.toLowerCase() === x ? "?" : x);
          fresh.push(j);
          b[j] = x;
        }
        j = next(j, d);
      }
      check(fresh.length && b[112]);
      let total = 0;
      function line(i, k) {
        while (b[next(i, -k)]) i -= k;
        let word = "",
          pts = 0,
          mult = 1;
        while (b[i]) {
          let p = fresh.includes(i) ? premium(i) : "";
          if (!fresh.includes(i)) linked = true;
          word += b[i];
          pts += points(b[i]) * (p === "TL" ? 3 : p === "DL" ? 2 : 1);
          mult *= p === "TW" ? 3 : p === "DW" ? 2 : 1;
          i = next(i, k);
        }
        if (word.length > 1) {
          check(lexicon.has(word.toLowerCase()));
          total += pts * mult;
        }
      }
      line(start, d);
      for (let i of fresh) line(i, 16 - d);
      check((linked || fresh.includes(112)) && total > 0);
      score[t] += total + (fresh.length === 7 ? 50 : 0);
      s.passes = 0;
      while (deck.length && h.length < 7) h.push(deck.pop());
      if (!h.length) end();
    },
    [],
    "H8 H CAT",
  );
}
function rackPips(rack) {
  return sum(rack.map((x) => (x === "*" ? 30 : +x.slice(1))));
}
export function tilesGame(s, v, add) {
  const { game_slug: g, turn: t, score, deck, pile, melds } = s;
  v.info = "Scores " + score.join(" / ");
  if (g === "mahjong_match") {
    const a = s.tiles;
    v.width = 8;
    v.cells = a;
    const free = (i) => i % 8 === 0 || i % 8 === 7 || !a[i - 1] || !a[i + 1];
    const pairs = () =>
      a.flatMap((x, i) =>
        x && free(i)
          ? a.flatMap((y, j) => (j > i && x === y && free(j) ? [[i, j]] : []))
          : [],
      );
    const mix = () => {
      const left = shuffle(a.filter(Boolean));
      let i = a.findIndex(Boolean),
        j = a.findLastIndex(Boolean);
      a[i] = left.pop();
      remove(left, a[i]);
      a[j] = a[i];
      a.forEach((x, k) => {
        if (x && k !== i && k !== j) a[k] = left.pop();
      });
    };
    v.detail = "Pair identical tiles with an open side.";
    for (let [i, j] of pairs())
      add(
        "Pair " + i + " + " + j,
        () => {
          a[i] = a[j] = "";
          score[t]++;
          if (!a.some(Boolean)) result(s, ...score);
          else if (!pairs().length) mix();
        },
        [i, j],
      );
    if (!pairs().length && a.some(Boolean))
      add("Shuffle", () => {
        mix();
        s.turn = t;
      });
    return;
  }
  const finished = s.winner !== null && s.forfeit == null;
  if (g === "phase10") {
    // The last round ends before the usual redeal banks the laid phases.
    const phasesDone = score.map((n, i) => n + Number(s.laid[i]));
    v.info = "Phases completed " + phasesDone.join(" / ");
  }
  if (g === "mahjong") v.info = "Mahjong";
  if (g === "rummikub") {
    v.info = finished
      ? "Rack points " + s.hands.map(rackPips).join(" / ") + " · Lowest wins"
      : "Rummikub";
  }
  v.info += " · Stock " + deck.length;
  if (g === "scrabble") return wordGame(s, v, add);
  const h = s.hands[t],
    last = pile.at(-1),
    phase = g === "phase10",
    mah = g === "mahjong";
  const stay = () => (s.turn = t);
  v.detail = "Table " + melds.map((m) => m.a.join(" ")).join(" / ");
  if (phase && !finished)
    v.detail +=
      " · Phase " +
      (score[v.seat] + 1) +
      " · " +
      phases[score[v.seat]] +
      " · S set, R run, C color";
  if (g === "rummikub")
    v.detail += s.open[v.seat]
      ? " · Extend or rearrange groups"
      : " · Open with 30 points in sets or runs. Jokers score zero.";
  if (mah) v.detail += " · Four groups and a pair · Honors H cannot run";
  if (mah || phase) v.info += " · Discard " + (last || "–");
  if (!s.drawn) {
    if (!s.played && deck.length)
      add("Draw", () => {
        h.push(deck.pop());
        if (mah || phase) {
          s.drawn = true;
          stay();
        }
      });
    else if (phase && pile.length > 1)
      add("Recycle", () => {
        deck.push(...shuffle(pile.splice(0, pile.length - 1)));
        stay();
      });
    else if (mah || phase) add("End round", () => (s.winner = -1));
    else if (!s.played)
      add("Pass", () => {
        if (s.pass) result(s, ...s.hands.map((a) => -rackPips(a)));
        s.pass = true;
      });
    if (phase && last && last !== "Skip")
      add("Take discard", () => {
        h.push(pile.pop());
        s.drawn = true;
        stay();
      });
    if (mah && last) {
      if (complete([...h, last].sort()))
        add("Win on discard", () => (s.winner = t));
      if (h.filter((x) => x === last).length >= 2)
        add("Pong", () => {
          remove(h, last);
          remove(h, last);
          melds.push({ a: [last, last, pile.pop()] });
          s.drawn = true;
          stay();
        });
    }
    if (mah || phase) return;
  }
  function out() {
    s.pass = false;
    if (!phase) s.played = true;
    if (h.length) return;
    if (!phase || score[t] === 9 || (score[1 - t] === 9 && s.laid[1 - t])) {
      s.winner = !phase || score[t] === 9 ? t : 1 - t;
      return;
    }
    score.forEach((x, i) => {
      if (s.laid[i]) score[i] = Math.min(9, x + 1);
    });
    Object.assign(s, tileStart(g), { score, drawn: false });
  }
  if (mah && complete(h.slice().sort()))
    add("Declare win", () => (s.winner = t));
  if (!mah) {
    if (!phase || !s.laid[t])
      add(
        phase ? "Lay phase" : "Meld",
        (input) => {
          const groups = input
              .trim()
              .split(/\s*\/\s*/)
              .map((x) => x.split(/\s+/)),
            req = phases[score[t]].split(" ");
          if (phase) check(groups.length === req.length);
          let points = 0;
          groups.forEach((a, i) => {
            for (const x of a) {
              remove(h, x);
              if (x !== "*") points += +x.slice(1);
            }
            let type = phase ? req[i][0] : matches(a, "S", false) ? "S" : "R";
            check(
              (phase ? a.length === +req[i][1] : a.length >= 3) &&
                matches(a, type, phase),
            );
            melds.push({ a, type });
          });
          if (!phase) {
            check(s.open[t] || points >= 30);
            s.open[t] = true;
          } else s.laid[t] = true;
          stay();
          out();
        },
        [],
        "R10 B10 G10 / R1 R2 R3",
      );
    if (!phase && s.open[t] && melds.length) {
      // The replacement must conserve every tile already on the table.
      add(
        "Rearrange",
        (input) => {
          const old = melds.flatMap((m) => m.a);
          const before = h.length;
          const groups = input
            .trim()
            .split(/\s*\/\s*/)
            .map((text) => {
              const a = text.split(/\s+/);
              for (const x of a) remove(old.includes(x) ? old : h, x);
              const type = matches(a, "S", false) ? "S" : "R";
              check(a.length >= 3 && matches(a, type, false));
              return { a, type };
            });
          check(!old.length && h.length < before);
          s.melds = groups;
          stay();
          out();
        },
        [],
        "All groups separated by /",
      );
    }
    if (phase ? s.laid[t] : s.open[t])
      melds.forEach(({ a, type }, i) => {
        for (const x of new Set(h))
          if (matches([...a, x], type, phase))
            add("Add " + x + " to " + (i + 1), () => {
              remove(h, x);
              a.push(x);
              stay();
              out();
            });
      });
    if (!phase && s.pass === false && s.played)
      add("Finish turn", () => (s.played = false));
  }
  if (phase || mah)
    for (let x of new Set(h))
      add("Discard " + x, () => {
        remove(h, x);
        pile.push(x);
        s.drawn = false;
        if (phase) {
          if (x === "Skip") stay();
          if (s.laid[t]) out();
        }
      });
}
