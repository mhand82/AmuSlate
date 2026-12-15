import { check } from "./common.mjs";
import { gridStart, grid } from "./grid.mjs";
import { diceStart, dice } from "./dice.mjs";
import { cardStart, cards } from "./cards.mjs";
import { tileStart, tilesGame } from "./tiles.mjs";
export const titles = {
  connect_four: "Connect Four",
  backgammon: "Backgammon",
  checkers: "Checkers",
  chess: "Chess",
  dots_and_boxes: "Dots and Boxes",
  go: "Go",
  gomoku: "Gomoku",
  othello: "Othello",
  tictactoe: "Tic-Tac-Toe",
  blackjack: "Blackjack",
  dominoes: "Dominoes",
  hearts: "Hearts",
  liars_dice: "Liar’s Dice",
  mahjong_match: "Mahjong Match",
  mahjong: "Mahjong (Turn-Based)",
  parcheesi: "Parcheesi",
  phase10: "Phase 10",
  rummikub: "Rummikub",
  scrabble: "Scrabble",
  snakes_and_ladders: "Snakes and Ladders",
  spades: "Spades",
  texas_holdem: "Texas Hold’em Poker",
  uno: "UNO",
  yahtzee: "Yahtzee",
};
export function start(game_slug) {
  check(typeof game_slug === "string" && Object.hasOwn(titles, game_slug));
  return {
    game_slug,
    rules_version: 1,
    turn: 0,
    winner: null,
    ...(gridStart(game_slug) ||
      diceStart(game_slug) ||
      cardStart(game_slug) ||
      tileStart(game_slug)),
  };
}
function options(s, seat, active) {
  const { game_slug: g, turn, hands, winner } = s;
  const view = {
      seat,
      turn,
      winner,
      game_slug: g,
      rules_version: 1,
      actions: [],
    },
    moves = new Map();
  if (hands) {
    view.hand = hands[seat].slice();
    view.remaining = hands[1 - seat].length;
  }
  const add = (id, execute, cells = [], hint) => {
    if (active && seat === turn && winner === null) {
      moves.set(id, execute);
      view.actions.push({ id, cells, hint });
    }
  };
  const rules = s.n
    ? grid
    : s.dice || s.pos || g === "liars_dice"
      ? dice
      : s.tiles || s.melds
        ? tilesGame
        : cards;
  rules(s, view, add);
  return { view, moves };
}
export const project = (s, seat, active = true) =>
  options(s, seat, active).view;
export function move(original, seat, id, input = "") {
  check(typeof input === "string" && input.length <= 512);
  const s = structuredClone(original);
  const fn = options(s, seat, true).moves.get(id);
  check(fn);
  s.turn = 1 - seat;
  fn(input);
  return s;
}
