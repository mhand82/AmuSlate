import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { execFileSync } from 'node:child_process';
import { Script } from 'node:vm';
import { posix } from 'node:path';
import { adaptGameHaptics } from '../game-haptics-build.mjs';

const source = new URL('../src/', import.meta.url);
const read = path => readFile(new URL(path, source), 'utf8');

test('each of the 31 library links resolves to a distinct game with valid scripts', async () => {
  const page = await read('pages/player.html');
  const paths = [...page.matchAll(/href="(assets\/games\/[^"]+\.html)"/g)].map(match => match[1]);
  assert.equal(paths.length, 31);
  assert.equal(new Set(paths).size, paths.length);
  for (const path of paths) {
    const html = await read(path);
    assert.match(html, /<title>[^<]+<\/title>/i, path);
    const scripts = [...html.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/gi)];
    assert.ok(scripts.length, path);
    for (const [tag, script] of scripts) {
      if (tag.startsWith('<script type="module">')) {
        execFileSync(process.execPath, ['--input-type=module','--check'], {input:script});
      } else new Script(script, {filename:path});
    }
    if (path.includes('/card-tile-dice/')) {
      assert.match(html, /id="mode-badge"/, path);
      assert.match(html, /id="modal-rules"/, path);
      assert.doesNotMatch(html, /document\.write\((topChromeHTML|commonModalsHTML)/, path);
    }
  }
});

test('all 29 original game exports adapt to one shared controller without changing URLs', async () => {
  const page = await read('pages/player.html');
  const paths = [...page.matchAll(/href="(assets\/games\/[^"]+\.html)"/g)].map(match => match[1]);
  const standalone = paths.indexOf('assets/games/tidebreak.html');
  assert.notEqual(standalone, -1);
  paths.splice(standalone, 1);
  const moonshine = paths.indexOf('assets/games/moonshine-trail.html');
  assert.notEqual(moonshine, -1);
  paths.splice(moonshine, 1);
  assert.equal(paths.length, 29);
  await read('assets/games/browser-haptics.js');
  for (const path of paths) {
    const original = await read(path);
    const adapted = adaptGameHaptics(original, path);
    const script = posix.relative(posix.dirname(path), 'assets/games/browser-haptics.js');
    assert.equal(adapted.split('<script src="' + script + '"></script>').length, 2, path);
    assert.doesNotMatch(adapted, /navigator\.vibrate/, path);
    assert.match(adapted, /window\.AmuslateHaptics\.(effect|pulse)/, path);
    for (const [, inline] of adapted.matchAll(/<script\b[^>]*>([\s\S]*?)<\/script>/gi)) new Script(inline, { filename: path });
    assert.equal(await read(path), original);
  }
});
