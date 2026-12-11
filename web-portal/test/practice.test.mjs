import assert from 'node:assert/strict';
import test from 'node:test';
import { EMPTY_BOARD, matchStatus, playCell, tableNames } from '../src/assets/practice-rules.js';

test('players who choose matching first names appear by full name only at that table', () => {
  const first = { first: 'Matt', last: 'Hand', username: 'boardrook', display: 'first' };
  const second = { first: 'Matt', last: 'Huff', username: 'paperknight', display: 'first' };
  assert.deepEqual(tableNames([first, second]), ['Matt Hand', 'Matt Huff']);
  assert.deepEqual(tableNames([first, { ...second, display: 'username' }]), ['Matt', 'paperknight']);
  assert.deepEqual(tableNames([first]), ['Matt']);
});

test('reachable board outcomes and turn order match standard Tic-tac-toe', () => {
  const seen = new Set();
  const counts = { X: 0, O: 0, draw: 0 };
  function visit(board, depth) {
    if (seen.has(board)) return;
    seen.add(board);
    const { winner, draw, turn } = matchStatus(board);
    if (winner) counts[winner]++;
    else if (draw) counts.draw++;
    else assert.equal(turn, depth % 2 === 0 ? 'X' : 'O');
    for (let index = 0; index < 9; index++) {
      const next = playCell(board, index);
      if (!turn || board[index] !== '-') assert.equal(next, board);
      else {
        assert.equal(next, board.slice(0, index) + turn + board.slice(index + 1));
        visit(next, depth + 1);
      }
    }
  }
  visit(EMPTY_BOARD, 0);
  assert.equal(seen.size, 5478);
  assert.deepEqual(counts, { X: 626, O: 316, draw: 16 });
});
