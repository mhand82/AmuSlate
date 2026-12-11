import test from 'node:test';
import assert from 'node:assert/strict';
import { createSessionFetch } from '../src/assets/session-fetch.mjs';

const url = 'https://example.test/rest/v1/rpc/apply_authoritative_command';
const grant = (accountId, accessToken) => ({ accountId, accessToken, refreshToken: 'refresh-' + accessToken });
const options = accessToken => ({
  method: 'POST', headers: { Authorization: 'Bearer ' + accessToken, apikey: 'public' },
  body: JSON.stringify({ p_action_id: 'unchanged', p_expected_version: 4, p_command: { column: 2 } }),
});
const denied = () => new Response(null, { status: 401 });
const accepted = () => Response.json({ ok: true });
const refreshed = (id, token) => ({ user: { id }, access_token: token, refresh_token: 'refresh-' + token });

test('a request prepared under another account or stale grant never reaches transport', async () => {
  let calls = 0;
  const request = createSessionFetch({
    getSession: () => grant('B', 'b'),
    renew: () => { throw new Error('must not renew'); },
    fetch: async () => { calls++; return denied(); },
  });
  assert.equal((await request(url, options('a'))).status, 503);
  assert.equal(calls, 0);
});

test('a response from a replaced session is discarded without renewal even for the same account', async () => {
  let active = grant('A', 'old');
  let calls = 0;
  const request = createSessionFetch({
    getSession: () => active,
    renew: () => { throw new Error('must not renew'); },
    fetch: async () => {
      calls++;
      active = grant('A', 'new-login');
      return accepted();
    },
  });
  assert.equal((await request(url, options('old'))).status, 503);
  assert.equal(calls, 1);
});

test('signing out during renewal prevents replay and does not populate a replacement session', async () => {
  let active = grant('A', 'old');
  let calls = 0;
  const replacement = grant('B', 'other');
  const request = createSessionFetch({
    getSession: () => active,
    renew: async () => { active = replacement; return refreshed('A', 'rotated'); },
    fetch: async () => { calls++; return denied(); },
  });
  assert.equal((await request(url, options('old'))).status, 503);
  assert.equal(calls, 1);
  assert.equal(replacement.accessToken, 'other');
});

test('concurrent expired requests share one renewal and retry their exact bodies', async () => {
  const active = grant('A', 'old');
  let renewals = 0;
  const calls = [];
  const request = createSessionFetch({
    getSession: () => active,
    renew: async token => {
      assert.equal(token, 'refresh-old');
      renewals++;
      return refreshed('A', 'rotated');
    },
    fetch: async (target, opts) => {
      calls.push([target, opts.headers.Authorization, opts.body]);
      return opts.headers.Authorization === 'Bearer old' ? denied() : accepted();
    },
  });
  const original = options('old');
  const second = { ...original, body: '{"different":"read"}' };
  assert.deepEqual((await Promise.all([request(url, original), request(url, second)])).map(r => r.status), [200, 200]);
  assert.equal(renewals, 1);
  assert.equal(active.refreshToken, 'refresh-rotated');
  assert.deepEqual(calls, [
    [url, 'Bearer old', original.body], [url, 'Bearer old', second.body],
    [url, 'Bearer rotated', original.body], [url, 'Bearer rotated', second.body],
  ]);
});

test('a renewal for the wrong account is refused without replay', async () => {
  const active = grant('A', 'old');
  let calls = 0;
  const request = createSessionFetch({
    getSession: () => active,
    renew: async () => refreshed('B', 'other'),
    fetch: async () => { calls++; return denied(); },
  });
  assert.equal((await request(url, options('old'))).status, 401);
  assert.equal(active.accessToken, 'old');
  assert.equal(calls, 1);
});

test('a replay response is discarded if sign-out happens while it is in flight', async () => {
  let active = grant('A', 'old');
  let calls = 0;
  const request = createSessionFetch({
    getSession: () => active,
    renew: async () => refreshed('A', 'rotated'),
    fetch: async () => {
      if (++calls === 1) return denied();
      active = null;
      return accepted();
    },
  });
  assert.equal((await request(url, options('old'))).status, 503);
  assert.equal(calls, 2);
});
