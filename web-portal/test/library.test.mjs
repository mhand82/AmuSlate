import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { Script } from 'node:vm';

const source = new URL('../src/', import.meta.url);
const read = path => readFile(new URL(path, source), 'utf8');

test('each of the 29 library links resolves to a distinct game with valid scripts', async () => {
  const page = await read('pages/player.html');
  const paths = [...page.matchAll(/href="(assets\/games\/[^"]+\.html)"/g)].map(match => match[1]);
  assert.equal(paths.length, 29);
  assert.equal(new Set(paths).size, paths.length);
  for (const path of paths) {
    const html = await read(path);
    assert.match(html, /<title>[^<]+<\/title>/i, path);
    const scripts = [...html.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/gi)];
    assert.ok(scripts.length, path);
    for (const [, script] of scripts) new Script(script, { filename: path });
    if (path.includes('/card-tile-dice/')) {
      assert.match(html, /id="mode-badge"/, path);
      assert.match(html, /id="modal-rules"/, path);
      assert.doesNotMatch(html, /document\.write\((topChromeHTML|commonModalsHTML)/, path);
    }
  }
});
