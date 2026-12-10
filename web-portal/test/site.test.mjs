import assert from 'node:assert/strict';
import { access, readFile } from 'node:fs/promises';
import test from 'node:test';

const output = new URL('../dist/', import.meta.url);
const readPage = (name) => readFile(new URL(name, output), 'utf8');
const pages = ['index.html', 'player.html', 'getting-started.html', 'support.html'];

test('every public page has working navigation and keeps the admin preview off the menu', async () => {
  for (const page of pages) {
    const html = await readPage(page);
    const navigation = html.match(/<nav aria-label="Main navigation">([\s\S]*?)<\/nav>/)?.[1];
    assert.ok(navigation, page);
    assert.deepEqual([...navigation.matchAll(/href="([^"]+)"/g)].map((match) => match[1]), pages.slice(1), page);
    assert.doesNotMatch(html, /href="(?:\.\/)?admin\.html\b|name="robots"|\{\{\w+\}\}/, page);
    const current = [...html.matchAll(/href="([^"]+)"[^>]* aria-current="page"/g)].map((match) => match[1]);
    assert.deepEqual(current, [page === 'index.html' ? './' : page], page);
    for (const [, link] of html.matchAll(/(?:href|src)="(?!https?:|#)([^"#]+)"/g)) {
      await access(new URL(link, output));
    }
  }

  const admin = await readPage('admin.html');
  assert.match(admin, /name="robots" content="noindex, nofollow"/);
  assert.doesNotMatch(admin, /href="(?:\.\/)?admin\.html\b/);
});

test('the public build keeps browser play and links support to the project issue form', async () => {
  const [home, player, gettingStarted, support] = await Promise.all(pages.map(readPage));
  assert.match(home, /href="player\.html">Play Tic-tac-toe/);
  assert.match(gettingStarted, /href="player\.html">Play Tic-tac-toe/);
  assert.equal(player.match(/data-cell/g)?.length, 9);
  assert.match(player, /src="assets\/player\.js"/);
  assert.match(support, /href="https:\/\/github\.com\/mhand82\/AmuSlate\/issues\/new\/choose"/);
});
