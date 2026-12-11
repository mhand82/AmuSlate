import assert from 'node:assert/strict';
import test from 'node:test';
import { spawnSync, spawn } from 'node:child_process';
import { existsSync } from 'node:fs';
import { createServer } from 'node:http';
import { once } from 'node:events';
import { mkdtemp, readFile, rm } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';

const configuredChrome = process.env.AMUSLATE_CHROME;
const chrome = configuredChrome && existsSync(configuredChrome) ? configuredChrome :
  ['google-chrome', 'chromium'].find(name =>
  spawnSync(name, ['--version'], { stdio: 'ignore' }).status === 0);

async function play() {
  const frame = document.querySelector('iframe');
  const doc = frame.contentDocument;
  const press = selector => doc.querySelector(selector).click();
  const drop = col => press('[data-column="' + col + '"]');
  const count = () => doc.querySelectorAll('.p1,.p2').length;
  const check = (value, message) => { if (!value) throw Error(message); };
  const delay = () => new Promise(resolve => setTimeout(resolve, 400));
  const start = () => press('[onclick="startC4()"]');
  start();
  drop(0);
  drop(1);
  check(count() === 1, 'human played during AI turn');
  await delay();
  check(count() === 2, 'AI reply missing');
  press('[onclick="undoC4()"]');
  check(count() === 0, 'undo left an AI turn');
  drop(0);
  start();
  await delay();
  check(count() === 0, 'old AI timer played into a new round');

  press('#c4m-2p');
  // Histories shared with the authoritative Connect Four SQL engine tests.
  for (const [moves, result] of [
    [[0,0,1,1,2,2,3], 'PLAYER 1'],
    [[0,1,0,1,0,1,0], 'PLAYER 1'],
    [[0,1,1,2,4,2,2,3,4,3,5,3,3], 'PLAYER 1'],
    [[6,5,5,4,2,4,4,3,2,3,1,3,3], 'PLAYER 1'],
    [[6,0,6,1,5,2,5,3], 'PLAYER 2'],
    [[2,2,2,6,5,1,3,6,2,6,0,1,5,0,3,4,2,2,5,4,3,1,1,4,4,0,6,3,1,3,0,3,1,0,6,5,4,0,4,6,5,5], 'DRAW'],
  ]) {
    start();
    for (const col of moves) drop(col);
    check(doc.querySelector('#endModal').classList.contains('open'), 'missing end dialog');
    check(doc.querySelector('#c4EndTitle').textContent.includes(result), 'incorrect outcome');
    drop(6);
    check(count() === moves.length, 'accepted move after game over');
    press('#endModal button');
  }
  const last = doc.querySelector('[data-column="6"]').getBoundingClientRect();
  check(last.right <= frame.clientWidth && last.width >= 44, 'phone column clipped or too small');
}

test('Connect Four in Chromium at phone width', { timeout: 30000 }, async t => {
  if (!chrome && !process.env.CI) return t.skip('Install Chromium or Google Chrome to run the browser suite');
  assert.ok(chrome, 'A working Chromium browser is required in CI');
  const game = await readFile(new URL('../src/assets/games/group-1/games/connect_four_v1.html', import.meta.url));
  const phone = await readFile(new URL('../src/assets/games/group-1/phone.css', import.meta.url));
  const harness = `<output>pending</output><iframe width="390" height="844" src="/game"></iframe>
    <script>window.onload = async () => {try {await (${play.toString()})(); document.querySelector('output').textContent='passed'}
    catch (error) {document.querySelector('output').textContent=String(error)}};</script>`;
  const server = createServer((req, res) => {
    if (req.url === '/phone.css') {
      res.writeHead(200, { 'Content-Type': 'text/css' });
      res.end(phone);
      return;
    }
    res.writeHead(200, { 'Content-Type': 'text/html;charset=utf-8' });
    res.end(req.url === '/game' ? game : harness);
  });
  server.listen(0, '127.0.0.1');
  await once(server, 'listening');
  t.after(() => server.close());
  const profile = await mkdtemp(join(tmpdir(), 'amuslate-browser-'));
  t.after(() => rm(profile, { force: true, recursive: true }));
  const child = spawn(chrome, ['--headless', '--disable-gpu', '--disable-dev-shm-usage',
    '--no-sandbox', '--no-first-run', '--user-data-dir=' + profile, '--virtual-time-budget=3000',
    '--dump-dom', 'http://127.0.0.1:' + server.address().port + '/'], { stdio: ['ignore','pipe','ignore'] });
  t.after(() => child.kill());
  let output = '';
  child.stdout.on('data', chunk => { output += chunk; });
  const [exit] = await once(child, 'close');
  assert.equal(exit, 0);
  assert.equal(output.match(/<output>(.*?)<\/output>/)?.[1], 'passed');
});
