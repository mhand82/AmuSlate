import { Chess } from "chess.js";
import { range, result } from "./common.mjs";
const sizes = {
  chess: 8,
  checkers: 8,
  go: 9,
  gomoku: 15,
  tictactoe: 3,
  othello: 8,
  dots_and_boxes: 9,
};
export function gridStart(g) {
  if (g === "connect_four") return { n: 7, b: Array(42).fill(0) };
  const n = sizes[g];
  if (!n) return;
  const b = Array(n * n).fill(0);
  if (g === "othello") {
    b[27] = b[36] = 2;
    b[28] = b[35] = 1;
  }
  if (g === "checkers")
    b.forEach((_, i) => {
      if ((i + Math.floor(i / 8)) % 2) b[i] = i < 24 ? 2 : i >= 40 ? 1 : 0;
    });
  const history =
    g === "chess" ? [new Chess().fen().split(" ").slice(0, 4).join(" ")] : [];
  return { b, n, history, score: [0, 0] };
}
const dirs = [
  [1, 0],
  [0, 1],
  [-1, 0],
  [0, -1],
];
const all = [...dirs, [1, 1], [1, -1], [-1, 1], [-1, -1]];
export function grid(s, v, add) {
  const { b, n, game_slug: g, turn: t } = s,
    p = t + 1,
    q = 3 - p;
  const step = (i, [x, y], k = 1) => {
    let a = (i % n) + x * k,
      c = Math.floor(i / n) + y * k;
    return i >= 0 && a >= 0 && a < n && c >= 0 && c < n ? c * n + a : -1;
  };
  const neighbors = (i) => dirs.map((d) => step(i, d)).filter((x) => x >= 0);
  const line = (i, d, a, c = b) => {
    let r = [];
    while ((i = step(i, d)) >= 0 && c[i] === a) r.push(i);
    return r;
  };
  const empty = b.flatMap((a, i) => (a ? [] : [i]));
  v.width = n;
  v.cells = b.map((a) => ["", "●", "○", "♛", "♕"][a]);
  v.info = "First ● · Second ○";
  if (g === "connect_four") {
    for (let x = 0; x < 7; x++) {
      if (b[x]) continue;
      let i = x;
      while (i + 7 < 42 && !b[i + 7]) i += 7;
      add(
        "Drop " + (x + 1),
        () => {
          b[i] = p;
          if (
            dirs
              .concat([
                [1, 1],
                [1, -1],
              ])
              .some(
                ([dx, dy]) =>
                  line(i, [dx, dy], p).length + line(i, [-dx, -dy], p).length >=
                  3,
              )
          )
            s.winner = t;
          else if (b.every(Boolean)) s.winner = -1;
        },
        [i],
      );
    }
    return;
  }
  if (g === "chess") {
    const c = new Chess(s.fen);
    v.cells = c
      .board()
      .flat()
      .map((x) =>
        x
          ? "♚♛♜♝♞♟♔♕♖♗♘♙"[
              "kqrbnp".indexOf(x.type) + (x.color === "w" ? 6 : 0)
            ]
          : "",
      );
    v.info = "First white · Second black" + (c.inCheck() ? " · Check" : "");
    for (const m of c.moves({ verbose: true }))
      add(
        m.lan,
        () => {
          c.move(m.lan);
          s.fen = c.fen();
          s.history.push(s.fen.split(" ").slice(0, 4).join(" "));
          if (c.isCheckmate()) s.winner = t;
          else if (
            c.isDraw() ||
            s.history.filter((x) => x === s.history.at(-1)).length >= 3
          )
            s.winner = -1;
        },
        [m.from, m.to].map(
          (x) => x.charCodeAt(0) - 97 + (8 - Number(x[1])) * 8,
        ),
      );
    return;
  }
  if (g === "checkers") {
    function moves(a, forced) {
      let jumps = [],
        walk = [];
      b.forEach((x, i) => {
        if (!x || (x - 1) % 2 !== a || (forced != null && forced !== i)) return;
        for (const d of all.slice(4)) {
          if (x < 3 && d[1] !== 2 * a - 1) continue;
          let j = step(i, d),
            k = step(i, d, 2);
          if (b[j] === 0) walk.push([i, j]);
          else if (b[j] && (b[j] - 1) % 2 !== a && b[k] === 0)
            jumps.push([i, k, j]);
        }
      });
      return jumps.length || forced != null ? jumps : walk;
    }
    for (const [i, j, k] of moves(t, s.forced))
      add(
        i + " → " + j,
        () => {
          b[j] = b[i];
          b[i] = 0;
          if (k != null) b[k] = 0;
          let crown = b[j] < 3 && (j < 8 || j >= 56);
          if (crown) b[j] += 2;
          s.forced = null;
          if (k != null && !crown && moves(t, j).length) {
            s.turn = t;
            s.forced = j;
          } else if (!moves(1 - t).length) s.winner = t;
          s.quiet = k != null || crown ? 0 : (s.quiet || 0) + 1;
          if (s.quiet >= 80 && s.winner == null) s.winner = -1;
        },
        [i, j],
      );
    return;
  }
  if (g === "dots_and_boxes") {
    v.cells = b.map((x, i) =>
      i % 2
        ? x
          ? Math.floor(i / n) % 2
            ? "│"
            : "─"
          : ""
        : (i % n) % 2
          ? v.cells[i]
          : "•",
    );
    v.info += " · Boxes " + s.score.join(" / ");
    for (let i of empty)
      if (i % 2)
        add(
          "Edge " + i,
          () => {
            b[i] = p;
            for (let j of neighbors(i))
              if ((j % n) % 2 && neighbors(j).every((k) => b[k])) {
                b[j] = p;
                s.score[t]++;
                s.turn = t;
              }
            if (s.score[0] + s.score[1] === 16) result(s, ...s.score);
          },
          [i],
        );
    return;
  }
  if (g === "othello") {
    function flips(i, a) {
      return all.flatMap((d) => {
        let r = line(i, d, 3 - a);
        return r.length && b[step(r.at(-1), d)] === a ? r : [];
      });
    }
    for (let i of empty) {
      const r = flips(i, p);
      if (r.length)
        add(
          "Flip " + i,
          () => {
            for (let j of [i, ...r]) b[j] = p;
            const can = (a) => empty.some((k) => !b[k] && flips(k, a).length);
            if (!can(q)) {
              s.turn = t;
              if (!can(p))
                result(
                  s,
                  ...[1, 2].map((a) => b.filter((x) => x === a).length),
                );
            }
          },
          [i],
        );
    }
    return;
  }
  if (g === "go") {
    function group(c, i) {
      let stones = new Set([i]),
        border = new Set();
      for (let j of stones)
        for (let k of neighbors(j))
          if (c[k] === c[i]) stones.add(k);
          else border.add(c[k]);
      return { stones, border };
    }
    for (let i of empty) {
      let c = b.slice();
      c[i] = p;
      for (let j of neighbors(i))
        if (c[j] === q) {
          let r = group(c, j);
          if (!r.border.has(0)) for (let k of r.stones) c[k] = 0;
        }
      if (!group(c, i).border.has(0) || s.history.includes(c.join("")))
        continue;
      add(
        "Place " + i,
        () => {
          s.history.push(c.join(""));
          s.b = c;
          s.pass = false;
        },
        [i],
      );
    }
    add("Pass", () => {
      if (s.pass) {
        let score = [0, 0, 6.5];
        b.forEach((x, i) => {
          if (x) score[x]++;
          else {
            let { border } = group(b, i);
            if (border.size === 1) score[[...border][0]]++;
          }
        });
        s.score = score.slice(1);
        result(s, ...s.score);
      }
      s.pass = true;
    });
    v.info +=
      s.winner !== null
        ? " · Area " + s.score.join(" / ")
        : " · Area scoring +6.5 for white" + (s.pass ? " · Passed" : "");
    return;
  }
  v.cells = b.map((x) => ["", "X", "O"][x]);
  v.info = "First X · Second O";
  for (let i of empty)
    add(
      "Place " + i,
      () => {
        b[i] = p;
        if (
          all.some(
            (d) =>
              1 +
                line(i, d, p).length +
                line(
                  i,
                  d.map((x) => -x),
                  p,
                ).length >=
              (n === 3 ? 3 : 5),
          )
        )
          s.winner = t;
        else if (empty.length === 1) s.winner = -1;
      },
      [i],
    );
}
