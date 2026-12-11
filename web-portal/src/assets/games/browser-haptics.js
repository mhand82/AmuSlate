/* Shared browser haptics for generated Amuslate game pages. */
(() => {
  'use strict';
  const key = 'amuslate-game-haptics';
  const selector = '#haptics-toggle,#haptics-btn,#btn-haptic-toggle';
  const coarse = window.matchMedia('(pointer: coarse)');
  const mobile = () => coarse.matches && navigator.maxTouchPoints > 0;
  const supported = () => mobile() && typeof navigator.vibrate === 'function';
  let enabled = true;
  let timer;
  function readPreference() {
    try { enabled = localStorage.getItem(key) !== 'off'; } catch { /* In-memory preference. */ }
  }
  readPreference();
  function sync() {
    for (const button of document.querySelectorAll(selector)) {
      button.hidden = !supported();
      button.textContent = enabled ? 'HAPTICS: ON' : 'HAPTICS: OFF';
      button.classList.toggle('active', enabled);
      button.setAttribute('aria-pressed', String(enabled));
    }
  }
  function visual() {
    const root = document.documentElement;
    root.setAttribute('data-amuslate-feedback', '');
    clearTimeout(timer);
    timer = setTimeout(() => root.removeAttribute('data-amuslate-feedback'), 140);
  }
  function pulse(pattern) {
    if (!enabled || !mobile() || document.visibilityState === 'hidden') return;
    if (navigator.userActivation && !navigator.userActivation.hasBeenActive) return;
    if (supported()) {
      try { if (navigator.vibrate(pattern)) return; } catch { /* Browser blocked vibration. */ }
    }
    visual();
  }
  function effect(id) {
    pulse(id === 47 ? [30, 30, 30] : id === 52 ? [60, 40, 80] :
      id === 14 ? 25 : id === 10 ? 12 : 18);
  }
  function toggle() {
    if (!supported()) return;
    enabled = !enabled;
    try { localStorage.setItem(key, enabled ? 'on' : 'off'); } catch { /* In-memory preference. */ }
    sync();
    if (enabled) effect(1);
    else {
      try { navigator.vibrate(0); } catch { /* Best effort cancellation. */ }
      clearTimeout(timer);
      document.documentElement.removeAttribute('data-amuslate-feedback');
    }
  }
  function bind(button) {
    if (button) button.addEventListener('click', toggle);
    sync();
  }
  window.AmuslateHaptics = Object.freeze({ get enabled() { return enabled; }, pulse, effect, toggle, bind });
  document.addEventListener('DOMContentLoaded', sync);
  window.addEventListener('pageshow', () => { readPreference(); sync(); });
  window.addEventListener('storage', event => {
    if (event.key === key || event.key === null) { readPreference(); sync(); }
  });
  coarse.addEventListener?.('change', sync);
})();
