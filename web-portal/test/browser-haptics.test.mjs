import test from 'node:test';
import assert from 'node:assert/strict';
import { readFile } from 'node:fs/promises';
import { runInNewContext } from 'node:vm';

const code = await readFile(new URL('../src/assets/games/browser-haptics.js', import.meta.url), 'utf8');
function fixture({ touch = true, vibration = true, stored = null, fail = false, denied = false } = {}) {
  const calls = [], attrs = new Map(), listeners = {};
  const button = { hidden: false, textContent: '', classList: { toggle() {} }, setAttribute(k,v) { attrs.set(k,v); } };
  const root = { setAttribute(k,v) { attrs.set(k,v); }, removeAttribute(k) { attrs.delete(k); } };
  const document = { documentElement: root, visibilityState: 'visible', querySelectorAll: () => [button],
    addEventListener: (k, f) => { listeners[k] = f; } };
  const navigator = { maxTouchPoints: touch ? 1 : 0 };
  if (vibration) navigator.vibrate = pattern => { calls.push(pattern); return !fail; };
  const window = { matchMedia: () => ({ matches: touch }), addEventListener: (k,f) => { listeners[k] = f; } };
  const localStorage = { getItem() { if (denied) throw Error('blocked'); return stored; },
    setItem(k,v) { if (denied) throw Error('blocked'); stored = v; } };
  runInNewContext(code, { window, document, navigator, localStorage, setTimeout: () => 1, clearTimeout() {} });
  listeners.DOMContentLoaded();
  return { api: window.AmuslateHaptics, calls, attrs, button, document, listeners, get stored() { return stored; } };
}

test('mobile defaults on, maps effects and persists opt-out across game pages', () => {
  const f = fixture();
  assert.equal(f.button.hidden, false);
  assert.equal(f.button.textContent, 'HAPTICS: ON');
  f.api.effect(47);
  assert.deepEqual(Array.from(f.calls[0]), [30,30,30]);
  f.api.toggle();
  assert.equal(f.stored, 'off');
  assert.equal(f.button.textContent, 'HAPTICS: OFF');
  assert.equal(f.attrs.get('aria-pressed'), 'false');
  assert.equal(f.calls.at(-1), 0);
  f.api.effect(52);
  assert.equal(f.calls.length, 2);
  const next = fixture({ stored: f.stored });
  assert.equal(next.api.enabled, false);
  next.api.effect(1);
  assert.equal(next.calls.length, 0);
  next.api.toggle();
  assert.equal(next.stored, 'on');
  assert.equal(next.calls[0], 18);
});

test('desktop hides the control and never vibrates even when the API exists', () => {
  const f = fixture({ touch: false });
  assert.equal(f.button.hidden, true);
  f.api.effect(1);
  f.api.toggle();
  assert.equal(f.calls.length, 0);
  assert.equal(f.attrs.has('data-amuslate-feedback'), false);
});

test('unsupported mobile and rejected vibration use a nonblocking visual fallback', () => {
  for (const options of [{ vibration: false }, { fail: true }]) {
    const f = fixture(options);
    assert.equal(f.button.hidden, !options.fail);
    f.api.effect(14);
    assert.equal(f.attrs.has('data-amuslate-feedback'), true);
  }
});

test('blocked storage remains usable and background pages stay quiet', () => {
  const f = fixture({ denied: true });
  f.api.toggle();
  assert.equal(f.api.enabled, false);
  f.api.toggle();
  const count = f.calls.length;
  f.document.visibilityState = 'hidden';
  f.api.effect(52);
  assert.equal(f.calls.length, count);
});
