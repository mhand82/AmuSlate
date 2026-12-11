import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import test from 'node:test';
import { runInNewContext } from 'node:vm';

const rulesPath = new URL('../src/assets/games/group-1/chess-rules.js', import.meta.url);
const { allLegal, positionAfter, inCheck } = runInNewContext(readFileSync(rulesPath, 'utf8') + '; AmuslateChessRules');
const square = (r,c) => 'abcdefgh'[c] + (8-r);

function position(fen, castle = '', ep = -1) {
  const board = fen.split('/').map(line => [...line].flatMap(c => /[1-8]/.test(c) ? Array(+c).fill('') : [c]));
  return { board, rights: { castle, ep } };
}
function count(state, side, depth) {
  const moves = allLegal(state.board, side, state.rights);
  if (depth === 1) return moves.length;
  return moves.reduce((sum, move) => sum + count(positionAfter(state.board, state.rights, move),
    side === 'w' ? 'b' : 'w', depth - 1), 0);
}
function getMove(state, side, from, to) {
  return allLegal(state.board, side, state.rights).find(m => square(m.fr,m.fc) === from && square(m.tr,m.tc) === to);
}

test('standard legal move tree and castling stress position', () => {
  const start = position('rnbqkbnr/pppppppp/8/8/8/8/PPPPPPPP/RNBQKBNR', 'KQkq');
  assert.deepEqual([1,2,3].map(depth => count(start, 'w', depth)), [20,400,8902]);
  const kiwipete = position('r3k2r/p1ppqpb1/bn2pnp1/3PN3/1p2P3/2N2Q1p/PPPBBPPP/R3K2R', 'KQkq');
  assert.deepEqual([1,2].map(depth => count(kiwipete, 'w', depth)), [48,2039]);
});

test('castling checks transit, moves the rook and consumes permanent rights', () => {
  const open = position('4k3/8/8/8/8/8/8/R3K2R', 'KQ');
  const after = positionAfter(open.board, open.rights, getMove(open,'w','e1','g1'));
  assert.equal(after.board[7].join(''), 'RRK');
  assert.equal(after.rights.castle, '');
  const rookMove = positionAfter(open.board, open.rights, getMove(open,'w','h1','h2'));
  assert.equal(rookMove.rights.castle, 'Q');
  const guarded = position('4kr2/8/8/8/8/8/8/R3K2R', 'KQ');
  assert.equal(getMove(guarded,'w','e1','g1'), undefined);
  assert.ok(getMove(guarded,'w','e1','c1'));
});

test('en passant removes the adjacent pawn and cannot expose the king', () => {
  const ep = 2*8+3;
  const state = position('4k3/8/8/3pP3/8/8/8/4K3','',ep);
  const after = positionAfter(state.board, state.rights, getMove(state,'w','e5','d6'));
  assert.equal(after.board[3][3], '');
  assert.equal(after.board[2][3], 'P');
  assert.equal(after.captured, 'p');
  assert.equal(after.rights.ep, -1);
  const pinned = position('k3r3/8/8/3pP3/8/8/8/4K3','',ep);
  assert.equal(getMove(pinned,'w','e5','d6'), undefined);
});

test('a cornered king has distinct stalemate and checkmate outcomes', () => {
  for (const [fen, check] of [['k7/2Q5/2K5/8/8/8/8/8', false], ['k7/1Q6/2K5/8/8/8/8/8', true]]) {
    const { board, rights } = position(fen);
    assert.equal(allLegal(board,'b',rights).length, 0);
    assert.equal(inCheck(board,'b'), check);
  }
});
