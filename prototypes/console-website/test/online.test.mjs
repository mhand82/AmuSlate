import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { runInNewContext } from 'node:vm';
import * as rules from '../src/assets/practice-rules.js';

test('two players resume matchmaking and play through a reload and a lost receipt', async () => {
  const script = await readFile(new URL('../src/assets/online.js', import.meta.url), 'utf8');
  const calls = [];
  let state = { match_id: 'fixture', board: '---------', active_seat: 0, version: 0, completed: false };
  const queued = new Set();
  let droppedOpeningRequest = false;

  function openPage(seat, storage = new Map()) {
    const address = 'player' + seat + '@example.test';
    const token = 'fixture-token-' + seat;
    const elements = new Map();
    const cells = [];
    const makeElement = () => ({
      dataset: {}, handlers: {}, setAttribute() {}, reset() {},
      append: (element) => cells.push(element),
      addEventListener(type, handler) { this.handlers[type] = handler; },
    });
    const element = (selector) => {
      if (!elements.has(selector)) elements.set(selector, makeElement());
      return elements.get(selector);
    };
    const root = { querySelector: element, querySelectorAll: () => cells };
    let poll;
    const request = async (url, options) => {
      const operation = url.split('/').at(-1);
      const body = JSON.parse(options.body);
      calls.push([operation, body]);
      if (operation.startsWith('amuslate_ttt_')) assert.equal(options.headers.Authorization, 'Bearer ' + token);
      switch (operation) {
        case 'otp': return Response.json({});
        case 'verify':
          assert.equal(body.email, address);
          return Response.json({ access_token: token });
        case 'amuslate_ttt_matchmake':
          queued.add(seat);
          if (queued.size === 2) return Response.json({ status: 'matched', match_id: state.match_id });
          return Response.json({ status: 'waiting' });
        case 'amuslate_ttt_board': return Response.json({ ...state, seat });
        case 'amuslate_ttt_move':
          assert.equal(body.p_match_id, state.match_id);
          assert.equal(body.p_expected_version, state.version);
          assert.equal(seat, state.active_seat);
          assert.equal(body.p_next_active_seat, 1 - seat);
          assert.equal(body.p_action_id, 'fixture-action-' + seat + '-' + state.version);
          if (state.version === 0 && !droppedOpeningRequest) {
            droppedOpeningRequest = true;
            throw new TypeError('Simulated request lost before acceptance');
          }
          const board = body.p_public_state.board;
          const changed = [...board].findIndex((mark, index) => mark !== state.board[index]);
          assert.equal(board, rules.playCell(state.board, changed));
          const result = rules.matchStatus(board);
          state = { ...state, board, active_seat: 1 - seat, version: state.version + 1,
            completed: Boolean(result.winner || result.draw) };
          if (state.version === 1) throw new TypeError('Simulated lost receipt');
          return Response.json({ version: state.version });
        default: throw new Error('Unexpected request ' + operation);
      }
    };
    runInNewContext(script.replace(/^import .*;$/gm, ''), {
      ...rules, config: { projectUrl: 'https://fixture.supabase.co', publishableKey: 'sb_publishable_fixture' },
      document: { querySelector: () => root, createElement: makeElement },
      sessionStorage: {
        getItem: (key) => storage.get(key),
        setItem: (key, value) => storage.set(key, value),
        removeItem: (key) => storage.delete(key),
      },
      fetch: request, AbortSignal,
      FormData: class { get(key) { return { email: address, code: '123456' }[key]; } },
      crypto: { randomUUID: () => 'fixture-action-' + seat + '-' + state.version },
      setInterval: (handler) => { poll = handler; },
    });
    const settle = () => new Promise((resolve) => setImmediate(resolve));
    return {
      cells, element, settle, storage,
      async fire(selector, type) {
        element(selector).handlers[type]({ preventDefault() {} });
        await settle();
      },
      async tick() { poll(); await settle(); },
      async move(index) {
        assert.equal(cells[index].disabled, false);
        cells[index].handlers.click();
        await settle();
      },
    };
  }

  let x = openPage(0);
  const o = openPage(1);
  for (const page of [x, o]) {
    await page.fire('#online-sign-in', 'submit');
    assert.equal(page.element('#online-verify').hidden, false);
    await page.fire('#online-verify', 'submit');
    await page.fire('#online-find', 'click');
    if (page === x) {
      const expiredStorage = new Map(x.storage);
      const queueKey = [...expiredStorage.keys()].find((key) => key.endsWith(':queue'));
      expiredStorage.set(queueKey, String(Date.now() - 1));
      const before = calls.length;
      const expired = openPage(0, expiredStorage);
      await expired.settle();
      assert.equal(expired.element('#online-find').hidden, false);
      assert.equal(expired.element('#online-cancel').hidden, true);
      assert.equal(calls.length, before);
      x = openPage(0, x.storage);
      await x.settle();
      assert.match(x.element('#online-status').textContent, /Waiting for an opponent/);
      assert.equal(x.element('#online-cancel').hidden, false);
    }
  }
  await x.tick();
  await x.move(0);
  assert.equal(x.cells[0].textContent, '');
  assert.equal(x.element('#online-retry').hidden, false);
  assert.equal(x.cells[1].disabled, true);
  const resumed = openPage(0, x.storage);
  await resumed.settle();
  assert.match(resumed.element('#online-status').textContent, /Saved move awaiting confirmation/);
  assert.ok(resumed.cells.every((cell) => cell.disabled));
  await resumed.fire('#online-retry', 'click');
  assert.equal(resumed.cells[0].textContent, 'X');
  assert.equal(resumed.element('#online-retry').hidden, true);
  const openingRequests = calls
    .filter(([operation, args]) => operation === 'amuslate_ttt_move' && args.p_expected_version === 0)
    .map(([, args]) => args);
  assert.equal(openingRequests.length, 2);
  assert.deepEqual(openingRequests[0], openingRequests[1]);
  assert.match(resumed.element('#online-status').textContent, /Opponent/);
  for (const [player, opponent, cell] of [[o, resumed, 3], [resumed, o, 1], [o, resumed, 4], [resumed, o, 2]]) {
    await player.tick();
    await player.move(cell);
    await opponent.tick();
  }
  for (const player of [resumed, o]) {
    assert.equal(player.cells.map((cell) => cell.textContent || '-').join(''), 'XXXOO----');
    assert.equal(player.element('#online-status').textContent, 'X wins.');
    assert.ok(player.cells.every((cell) => cell.disabled));
  }
  assert.equal(calls.filter(([operation]) => operation === 'verify').length, 2);
});
