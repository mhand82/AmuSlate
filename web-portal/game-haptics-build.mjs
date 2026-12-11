import { posix } from 'node:path';

// Change generated copies only. Unknown legacy hook layouts fail the build.
function once(html, pattern, replacement, path) {
  const matches = [...html.matchAll(pattern)];
  if (matches.length !== 1) throw new Error('Unexpected game haptic hook in ' + path + ': ' + pattern);
  return html.replace(pattern, () => replacement);
}

export function adaptGameHaptics(html, path) {
  html = adaptGameLayout(html, path);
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

/**
 * Keep the logical console surface intact on generated game pages. The legacy
 * width breakpoints reflow the board or override the uniform scale; they belong
 * to the original exports, not the console-matching browser edition.
 * On small screens dialogs alone may use the full viewport so setup and other
 * options retain 44 CSS pixel touch targets. Gameplay returns to the 5:3 fit.
 */
export function adaptGameLayout(html, path) {
  const card = path.includes('/card-tile-dice/');
  const outer = card ? '#amuslate-viewport' : '#viewport-wrap';
  const daily = path.includes('/casual-daily-puzzles/') || path === 'assets/games/sudoku.html';
  if (!html.includes('id="' + outer.slice(1) + '"') || (daily && !html.includes('id="screen"'))) {
    throw new Error('Unexpected console viewport in ' + path);
  }
  html = html.replace(/<style\b[^>]*>[\s\S]*?<\/style>/gi, style =>
    style.replace(/@media\s*\(\s*max-width\s*:\s*(?:640|700)px\s*\)/gi, '@media not all'));
  // The standalone exports also load external phone reflow stylesheets.
  // Do not load these in generated console-fit pages: their !important
  // transforms and block layouts otherwise override the native canvas.
  // Keep the separate phone-dialogs and puzzle-phone stylesheets intact.
  html = html.replace(/<link\b[^>]*\bhref=["'](?:\.\.\/)?(?:phone|dice-phone)\.css["'][^>]*>/gi, '');
  // Dots and Boxes used the physical viewport to size its inner grid as well
  // as scaling the whole console. Keep the native 340px board budget instead.
  if (path === 'assets/games/group-1/games/dots_and_boxes_v1.html') {
    html = once(html, /Math\.min\(340, window\.innerWidth - 24\)/g, '340', path);
  }
  const active = '.modal-backdrop:is(.active,.open)';
  const modalRoot = outer + ':has(' + active + ')';
  const css = [
    outer + '{flex:none;width:800px;height:480px;transform-origin:center center}',
    ...(daily ? ['#screen{flex:none;width:800px;height:480px}'] : []),
    '@media (max-width:799px), (max-height:479px){',
    modalRoot + '{width:100%;height:100%;transform:none!important;visibility:hidden}',
    ...(daily ? [modalRoot + ' #screen{width:100%;height:100%}'] : []),
    modalRoot + ' ' + active + '{visibility:visible;position:absolute;inset:0;overflow:auto;align-items:safe center;justify-content:safe center}',
    modalRoot + ' ' + active + ' :is(.modal-box,.modal-card){max-height:100%;min-width:0;overflow:auto;flex-shrink:0}',
    modalRoot + ' ' + active + ' :is(.modal-body,.setup-body,.dialog-body){min-height:0;overflow-y:auto}',
    modalRoot + ' ' + active + ' button{min-width:44px;min-height:44px}',
    modalRoot + ' ' + active + ' :is(.opt-group,.opt-row,.seg-row,.modal-footer,.setup-actions,.modal-header,.modal-hdr){flex-wrap:wrap}',
    '}',
    '@media (max-width:700px){',
    modalRoot + ' ' + active + ' :is(.setup-grid,.setup-body){grid-template-columns:minmax(0,1fr)}',
    modalRoot + ' ' + active + ' :is(.setup-left,.setup-right,.setup-col){min-width:0;max-width:100%;width:auto}',
    '}',
  ].join('\n');
  return once(html, /<\/head\s*>/gi, '<style id="amuslate-console-fit">' + css + '</style></head>', path);
}
