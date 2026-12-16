import test from 'node:test';
import assert from 'node:assert/strict';
import { cp, mkdir, mkdtemp, readFile, readdir, rm, stat, writeFile } from 'node:fs/promises';
import { tmpdir } from 'node:os';
import { join } from 'node:path';
import { spawnSync } from 'node:child_process';

const configNames = ['AMUSLATE_PREVIEW_AUTH_ORIGIN', 'AMUSLATE_PREVIEW_PUBLISHABLE_KEY', 'AMUSLATE_PREVIEW_INVITE_ONLY'];
const beta = {
  AMUSLATE_PREVIEW_AUTH_ORIGIN: 'https://beta.invalid',
  AMUSLATE_PREVIEW_PUBLISHABLE_KEY: 'sb_publishable_fixture',
  AMUSLATE_PREVIEW_INVITE_ONLY: '1',
};

async function fixture(t) {
  const root = await mkdtemp(join(tmpdir(), 'amuslate-build-'));
  t.after(() => rm(root, { recursive: true, force: true }));
  await cp(new URL('../build.mjs', import.meta.url), join(root, 'build.mjs'));
  await cp(new URL('../beta/', import.meta.url), join(root, 'beta'), {recursive:true});
  await cp(new URL('../game-haptics-build.mjs', import.meta.url), join(root, 'game-haptics-build.mjs'));
  await cp(new URL('../checkpoints.mjs', import.meta.url), join(root, 'checkpoints.mjs'));
  await cp(new URL('../game-display.mjs', import.meta.url), join(root, 'game-display.mjs'));
  await mkdir(join(root, 'src', 'pages'), { recursive: true });
  await mkdir(join(root, 'src', 'assets'), { recursive: true });
  await writeFile(join(root, 'src', 'layout.html'), '<title>{{title}}</title>{{content}}');
  for (const page of ['index', 'about', 'player', 'matches', 'admin', 'beta-invite']) {
    await writeFile(join(root, 'src', 'pages', page + '.html'), '<p>fixture</p>');
  }
  await writeFile(join(root, 'src', 'assets', 'fixture.txt'), 'current');
  function run(overrides = {}) {
    const env = { ...process.env };
    for (const name of configNames) delete env[name];
    return spawnSync(process.execPath, [join(root, 'build.mjs')], {
      env: { ...env, ...overrides }, encoding: 'utf8',
    });
  }
  const config = async () => JSON.parse(await readFile(join(root, 'dist', 'assets', 'preview-services.json'), 'utf8'));
  const assertClean = async () => {
    await assert.rejects(stat(join(root, 'dist')), { code: 'ENOENT' });
    assert.ok(!(await readdir(root)).some(name => name.startsWith('.build-')));
  };
  return { root, run, config, assertClean };
}

test('an invalid invite-only rebuild cannot leave the previous beta artifact', async t => {
  const f = await fixture(t);
  const good = f.run(beta);
  assert.equal(good.status, 0, good.stderr);
  assert.equal((await f.config()).inviteOnly, true);
  const bad = f.run({ AMUSLATE_PREVIEW_INVITE_ONLY: '1' });
  assert.notEqual(bad.status, 0);
  assert.match(bad.stderr, /needs an isolated account service/);
  await f.assertClean();
});

test('invalid or secret-shaped client config fails closed', async t => {
  const f = await fixture(t);
  for (const overrides of [
    { ...beta, AMUSLATE_PREVIEW_PUBLISHABLE_KEY: 'sb_secret_fixture' },
    { ...beta, AMUSLATE_PREVIEW_AUTH_ORIGIN: 'http://beta.invalid' },
  ]) {
    assert.equal(f.run(beta).status, 0);
    assert.notEqual(f.run(overrides).status, 0);
    await f.assertClean();
  }
});

test('offline rebuild replaces beta configuration and removes obsolete assets', async t => {
  const f = await fixture(t);
  assert.equal(f.run(beta).status, 0);
  const stale = join(f.root, 'dist', 'assets', 'obsolete.txt');
  await writeFile(stale, 'old');
  const offline = f.run();
  assert.equal(offline.status, 0, offline.stderr);
  assert.equal(await f.config(), null);
  await assert.rejects(stat(stale), { code: 'ENOENT' });
  assert.equal(await readFile(join(f.root, 'dist', 'assets', 'fixture.txt'), 'utf8'), 'current');
});

test('a missing source page cannot leave a partial or stale artifact', async t => {
  const f = await fixture(t);
  assert.equal(f.run(beta).status, 0);
  await rm(join(f.root, 'src', 'pages', 'admin.html'));
  assert.notEqual(f.run(beta).status, 0);
  await f.assertClean();
});
