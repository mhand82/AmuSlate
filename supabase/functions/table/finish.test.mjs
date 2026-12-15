import test from "node:test";
import assert from "node:assert/strict";
import { start, project, move, titles } from "./engine.mjs";

function play(s, id, input) {
  return move(s, s.turn, id, input);
}
function sequence(s, ...commands) {
  for (const id of commands) s = play(s, id);
  return s;
}
function first(s, limit, include = () => true) {
  for (let i = 0; i < limit && s.winner === null; i++) {
    const action = project(s, s.turn).actions.find(include);
    assert.ok(action, s.game_slug + " should have an available move");
    s = play(s, action.id);
  }
  return s;
}
const cases = {
  chess: (s) => sequence(s, "f2f3", "e7e5", "g2g4", "d8h4"),
  checkers: (s) => {
    s.b.fill(0);
    s.b[42] = 1;
    s.b[33] = 2;
    return play(s, "42 → 24");
  },
  dots_and_boxes: (s) => first(s, 40),
  go: (s) => sequence(s, "Pass", "Pass"),
  gomoku: (s) =>
    sequence(s, ...[0, 15, 1, 16, 2, 17, 3, 18, 4].map((i) => "Place " + i)),
  tictactoe: (s) => sequence(s, ...[0, 3, 1, 4, 2].map((i) => "Place " + i)),
  othello: (s) => first(s, 60),
  backgammon: (s) => {
    s.points.fill(0);
    s.points[23] = 1;
    s.off[0] = 14;
    s.dice = [1];
    return play(s, "24 → Off (1)");
  },
  blackjack: (s) => sequence(s, "Stand", "Stand"),
  dominoes: (s) => {
    s.hands[0] = ["12"];
    return first(s, 1);
  },
  hearts: (s) => first(s, 26),
  spades: (s) => first(s, 28),
  texas_holdem: (s) => sequence(s, ...Array(8).fill("Check")),
  uno: (s) => {
    s.hands[0] = ["Wild"];
    return play(s, "Wild G");
  },
  liars_dice: (s) => {
    s.hands = [[1], [1]];
    return sequence(s, "1 × 1", "Challenge");
  },
  mahjong_match: (s) => first(s, 36),
  mahjong: (s) => {
    s.drawn = true;
    s.hands[0] = "B1 B2 B3 C1 C2 C3 D1 D2 D3 H1 H1 H1 H2 H2".split(" ");
    return play(s, "Declare win");
  },
  parcheesi: (s) => {
    s.pawns[0] = [75, 75, 75, 74];
    s.dice = [1];
    return play(s, "Pawn 4 → 75 (1)");
  },
  phase10: (s) => {
    s.drawn = true;
    s.score[0] = 9;
    let cards = "R1 B1 Y1 G1 R1 / R2 R2 G2";
    s.hands[0] = cards.replace(" / ", " ").split(" ");
    return play(s, "Lay phase", cards);
  },
  rummikub: (s) => {
    s.hands[0] = ["R10", "G10", "B10"];
    return play(s, "Meld", "R10 G10 B10");
  },
  scrabble: (s) => {
    s.deck = [];
    s.hands[0] = ["C", "A", "T"];
    assert.throws(() => play(s, "Play word", "A1 H CAT"));
    return play(s, "Play word", "H8 H CAT");
  },
  snakes_and_ladders: (s) => {
    s.pos = [99, 99];
    return first(s, 400);
  },
};
cases.connect_four = (s) =>
  sequence(
    s,
    "Drop 1",
    "Drop 2",
    "Drop 1",
    "Drop 2",
    "Drop 1",
    "Drop 2",
    "Drop 1",
  );
cases.yahtzee = (s) => {
  for (let i = 0; i < 26; i++) {
    s = play(s, "Roll");
    s = first(s, 1, (a) => a.id.includes("+"));
  }
  return s;
};
for (const game in titles)
  test(game + " reaches a terminal position", () => {
    const s = cases[game](start(game));
    assert.ok([-1, 0, 1].includes(s.winner));
    assert.deepEqual(project(s, s.turn).actions, []);
    assert.throws(() => play(s, "Roll"));
  });

test("a joker or an existing table never supplies an extra rack tile", () => {
  const s = start("rummikub");
  s.open[0] = true;
  s.melds = [{ type: "R", a: ["R1", "R2", "R3"] }];
  s.hands[0] = ["R4"];
  assert.throws(() => play(s, "Rearrange", "R2 R3 R4"));
  assert.throws(() => play(s, "Rearrange", "R1 R2 R3 R4 R5"));
  assert.equal(play(s, "Rearrange", "R1 R2 R3 R4").winner, 0);
});
test("draw four cannot be matched by an unrelated four", () => {
  const s = start("uno");
  s.pile = ["+4"];
  s.color = "B";
  s.hands[0] = ["G4", "B7"];
  assert.throws(() => play(s, "G4"));
  assert.equal(play(s, "B7").turn, 1);
});
test("chess counts the starting position in repetition", () => {
  const cycle = ["g1f3", "g8f6", "f3g1", "f6g8"];
  assert.equal(sequence(start("chess"), ...cycle, ...cycle).winner, -1);
});
test("follow suit, validate exchanges and reject incomplete phases", () => {
  const s = start("hearts");
  s.table = ["K♣"];
  s.hands[0] = ["A♣", "J♦"];
  assert.throws(() => play(s, "J♦"));
  const word = start("scrabble");
  word.hands[0] = ["Z", "A", "F", "X", "T", "U", "B"];
  assert.throws(() => play(word, "Exchange", "ZZ"));
  assert.equal(play(word, "Exchange", "ZX").hands[0].length, 7);
  const phase = start("phase10");
  phase.drawn = true;
  phase.hands[0] = ["R1", "B1", "Y1"];
  assert.throws(() => play(phase, "Lay phase", "R1 B1 Y1"));
});

test("both seats see the tenth laid phase even without a final redeal", () => {
  const s = start("phase10");
  s.score = [9, 9];
  s.laid = [true, false];
  s.drawn = true;
  s.hands[0] = ["R1"];
  const end = play(s, "Discard R1");
  assert.equal(end.winner, 0);
  for (const seat of [0, 1])
    assert.match(project(end, seat).info, /Phases completed 10 \/ 9/);
});

test("blocked Rummikub shows the winning pip totals only after play", () => {
  const s = start("rummikub");
  s.deck = [];
  s.hands = [
    ["R10", "G13", "*"],
    ["B12", "R9", "G10", "*"],
  ];
  assert.doesNotMatch(project(s, 0).info, /Rack points/);
  const end = sequence(s, "Pass", "Pass");
  assert.equal(end.winner, 0);
  for (const seat of [0, 1])
    assert.match(project(end, seat).info, /Rack points 53 \/ 61/);
});
