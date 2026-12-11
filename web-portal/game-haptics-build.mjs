import { posix } from 'node:path';

// Change generated copies only. Unknown legacy hook layouts fail the build.
function once(html, pattern, replacement, path) {
  const matches = [...html.matchAll(pattern)];
  if (matches.length !== 1) throw new Error('Unexpected game haptic hook in ' + path + ': ' + pattern);
  return html.replace(pattern, () => replacement);
}

export function adaptGameHaptics(html, path) {
  const script = posix.relative(posix.dirname(path), 'assets/games/browser-haptics.js');
  if (path.includes('/group-1/games/')) {
    html = once(html, /const hapBtn = document\.getElementById\('haptics-toggle'\);[\s\S]*?(?=      const refBtn)/g,
      "const hapBtn = document.getElementById('haptics-toggle');\n      window.AmuslateHaptics.bind(hapBtn);\n", path);
    html = once(html, /pulse: function\(effectId\) \{[\s\S]*?(?=    refreshScreen:)/g,
      "pulse: function(effectId) { window.AmuslateHaptics.effect(effectId); },\n", path);
  } else if (path.includes('/card-tile-dice/')) {
    html = once(html, /function triggerHaptic\(effectId\) \{[\s\S]*?\n\}/g,
      "function triggerHaptic(effectId) {\n  if (!window.AmuslateHaptics.enabled) return;\n  window.__lastHapticEffect = effectId;\n  window.AmuslateHaptics.effect(effectId);\n}", path);
    html = once(html, /function toggleHaptics\(\) \{[\s\S]*?\n\}/g,
      "function toggleHaptics() { window.AmuslateHaptics.toggle(); }", path);
  } else if (path.includes('/casual-daily-puzzles/') || path === 'assets/games/sudoku.html') {
    html = once(html, /function haptic\(ms = 16\) \{[\s\S]*?\n  \}/g,
      "function haptic(ms = 16) { window.AmuslateHaptics.pulse(ms); }", path);
    html = once(html, /function toggleHaptics\(\) \{[\s\S]*?\n  \}/g,
      "function toggleHaptics() { window.AmuslateHaptics.toggle(); }", path);
  } else throw new Error('Unknown game haptic family: ' + path);
  if (/navigator\.vibrate/.test(html)) throw new Error('Unadapted vibration hook in ' + path);
  return once(html, /<head\b[^>]*>/gi,
    '<head><style>#haptics-toggle[hidden],#haptics-btn[hidden],#btn-haptic-toggle[hidden]{display:none!important}' +
    'html[data-amuslate-feedback]::after{content:"";position:fixed;inset:0;border:2px solid #777;pointer-events:none;z-index:2147483647}</style>' +
    '<script src="' + script + '"></script>', path);
}
