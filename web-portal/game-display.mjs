import { checkpoints } from './checkpoints.mjs';
import { posix } from 'node:path';

// Only generated documents are adapted. Keep the native setup and cancel paths.
export function gameDisplay(html, path) {
  if (path.endsWith('/phase10_v1.html')) {
    // The color table stores the emblem as "s", while the deck expects "sym".
    html = html.replaceAll('col:c.n,sym:c.sym,num:n', 'col:c.n,sym:c.s,num:n');
  }
  const library = posix.relative(posix.dirname(path), 'player.html') + '#library';
  const quit = /onclick="[^"]*closeModal\('(?:modal-quit|quitModal|quit-modal)'\);\s*(?:AmuslateShell\.)?openModal\('(?:modal-setup|setupModal|setup-modal)'\);?">[^<]+/g;
  if (html.match(quit)?.length !== 1) throw Error('Unknown quit flow in ' + path);
  const family = path.includes('/group-1/') ? 'strategy' : path.includes('/card-tile-dice/') ? 'cards' : 'daily';
  return checkpoints(html,path,posix.relative(posix.dirname(path),'assets')+'/').replace(quit, `data-return-library onclick="location.assign('${library}')">Quit to library`)
    .replace(/(id="(?:modal-quit|quitModal|quit-modal)"[\s\S]*?)(?:<p>[^<]*<\/p>|<div>[^<]*return to setup\?<\/div>)/i,
      '$1<p>Return to the library? You can continue a saved game on this device.</p>')
    .replace('</head>', '<style>' + styles + '</style></head>')
    .replace(/<body\b/, '<body data-game="' + family + '"')
    .replace('</body>', `<div id="save-bar"><a href="${library}">‹ Library</a><strong id="turn-label" hidden></strong><span aria-live="polite" id="save-label">Opening…</span></div><button id="game-zoom" type="button" aria-pressed="false">Enlarge</button>
      <script>(${fit.toString()})();</script></body>`);
}

function fit() {
  const body = document.body;
  const toggle = document.getElementById('game-zoom');
  function resize() {
    const narrow = innerWidth < 800 && innerHeight > innerWidth;
    const strategy = body.dataset.game === 'strategy';
    const width = narrow ? (strategy ? 480 : 688) : 800;
    const scorecard = !!document.querySelector('.score-cols');
    const height = narrow ? (strategy ? 840 : scorecard ? 1240 : 810) : 480;
    body.style.setProperty('--stack-height', height + 'px');
    body.classList.toggle('stack', narrow);
    const compact = innerWidth < 800 || innerHeight < 480;
    const side = compact && innerWidth >= innerHeight * 5 / 3 + 100;
    body.classList.toggle('side', side);
    const scale = Math.min((innerWidth - (side ? 100 : 0)) / width,
      (innerHeight - 48) / height, 2);
    body.style.setProperty('--fit', scale);
    body.style.setProperty('--detail', Math.max(1.25, scale * 1.5));
  }
  toggle.onclick = () => {
    const large = body.classList.toggle('detail');
    toggle.textContent = large ? 'Fit game' : 'Enlarge';
    toggle.setAttribute('aria-pressed', String(large));
    body.scrollTo(0, 0);
  };
  addEventListener('resize', resize);
  resize();
}

const styles = `
/* Native board coordinates stay unchanged. Reserve the border inside 800 × 480. */
.main-area { height:auto; min-height:0 }
.cw-center { height:100%; min-height:0 }
.hand-tray:has(#hand-cards) { height:148px; flex-shrink:0 }
.hand-area:has(#p10-hand), .rack-box:has(#rk-hand),
.workspace > div:has(> #mjt-hand), .dom-tray { height:158px!important; flex:none }
#hand-cards, #p10-hand, #rk-hand, #mjt-hand, #dom-hand {
  overflow-x:auto; min-width:0; flex-wrap:nowrap!important; padding:7px 0 2px;
}
:is(#hand-cards,#p10-hand,#rk-hand,#mjt-hand,#dom-hand) > * { flex:none }
.meld-table, .dom-chain { overflow:auto }
.mid-compass { grid-template-columns:110px 1fr 110px }
.mid-compass .trick-well { grid-column:auto; order:0; min-height:0 }
.trick-slot .std-card { width:46px; height:64px }
.stack .main-body .btn { font-size:14px }
.stack .main-body .workspace :is(.status-badge,.t-sq) { font-size:12px }
.stack .main-body .workspace .snl-cell { min-height:0 }
.stack .main-body .workspace .snl-board { grid-template-rows:repeat(10,minmax(0,1fr)) }
.snl-board { width:420px; height:420px; justify-self:center; align-self:center }
.snl-cell { font-size:10px; line-height:1; padding:1px }
.snl-cell > div { display:flex; gap:1px }
.snl-cell .tok-dot { padding:1px; border:0; font-size:8px }
.track-grid .t-sq { height:auto; aspect-ratio:1; font-size:11px }
.rail-btn, .main-body .btn { font-size:12px }
#game-zoom { display:none }
#save-bar {position:fixed;bottom:0;left:0;right:0;height:44px;background:#fff;display:flex;gap:12px;align-items:center;justify-content:center;font:600 14px system-ui;z-index:495;border-top:2px solid #181818}
#save-bar a {color:#151515;padding:9px 3px}
#turn-label {background:#141414;color:white;padding:6px 12px;border-radius:6px;text-transform:uppercase}
#save-label {font-weight:500}
#save-label.save-warning {font-weight:800;text-decoration:underline}
body:has(.modal-backdrop:is(.active,.open)) #save-bar {display:none}
body:not(:has(.modal-backdrop:is(.active,.open))) {padding-bottom:48px!important;box-sizing:border-box}
@media(max-width:799px),(max-height:479px){
 #save-bar {right:80px;gap:6px;font-size:12px}
 #turn-label {padding:5px}
 #save-label {max-width:78px;text-align:center}
}
@media(max-width:365px){#save-bar {font-size:11px;gap:3px} #save-label{max-width:60px}}
body:not(:has(.modal-backdrop:is(.active,.open))) {
  overflow:hidden; align-items:center; justify-content:center;
}
body:not(:has(.modal-backdrop:is(.active,.open))) :is(#viewport-wrap,#amuslate-viewport) {
  transform:scale(var(--fit))!important;
}
body.stack:not(:has(.modal-backdrop:is(.active,.open))) :is(#viewport-wrap,#amuslate-viewport,#screen) {
  width:688px; height:var(--stack-height);
}
body.stack[data-game=strategy]:not(:has(.modal-backdrop:is(.active,.open))) #viewport-wrap {
  width:480px; height:840px;
}
.stack .main-area { grid-template: 424px 1fr auto / 1fr }
.stack .board-zone { grid-row:1 }
.stack .right-hud { grid-row:2; display:grid; grid-template-columns:1fr 1fr; overflow:auto; font-size:15px }
.stack .main-area .left-rail { grid-row:3; display:grid; grid-template-columns:repeat(3,1fr) }
.stack .main-area .btn { min-height:68px; font-size:17px }
.stack .main-body, .stack #workspace { flex-wrap:wrap; align-content:flex-start }
.stack .main-body .workspace { flex:none; width:100%; height:436px }
.stack #workspace > :not(#left-rail) { height:436px }
.stack :is(.main-body,#workspace) :is(.left-rail,#left-rail) {
  order:2; width:100%; height:324px; display:grid; grid-template-columns:repeat(3,1fr);
  grid-auto-rows:1fr; gap:6px; padding:6px; border-top:2px solid;
}
.stack .main-body .workspace:has(.score-cols) { height:866px }
.stack .sc-table { font-size:20px }
.stack button.sc-row { height:96px; align-items:center }
.stack .dice-tray { height:118px }
.stack .die-btn { width:92px; height:96px; font-size:30px }
.stack #roll-btn { min-height:78px }
.stack .lower-tray { height:252px; flex:none }
.stack .ctrl-box { width:310px }
.stack .workspace .act-grid .btn, .stack .workspace #roll-snl,
.stack .workspace .bid-controls .btn,
.stack .workspace .par-layout .btn { min-height:96px; min-width:96px; font-size:17px; padding:3px }
.stack #dom-hand { display:grid!important; grid-template-columns:repeat(4,1fr); gap:4px!important }
.stack #dom-hand .dom-tile { width:100%; height:96px }
.stack #dom-hand .dom-half { font-size:20px }
.stack .dom-tray { height:280px!important }
.stack .rail-group { display:contents }
.stack .rail-btn { font-size:23px; min-height:0 }
.stack .rail-sub { font-size:18px }
.modal-backdrop :is(.modal-body,.setup-body,.dialog-body,.modal-box) { font-size:14px }
.modal-backdrop :is(.dialog-btn-row,.modal-footer) { flex-wrap:wrap }
@media(max-width:799px),(max-height:479px) {
  .modal-backdrop :is(button,.btn,.btn-action,.seg-btn,.opt-btn,.pill-btn) { font-size:13px }
  .modal-backdrop :is(.modal-box,.modal-card) { max-width:100%; box-sizing:border-box }
  .modal-backdrop .setup-body { overflow:auto }
  .modal-backdrop .setup-left { flex-shrink:0 }
  body:not(:has(.modal-backdrop:is(.active,.open))) { padding-bottom:46px; box-sizing:border-box }
  body.side:not(:has(.modal-backdrop:is(.active,.open))) { padding:0 100px 0 0 }
  body:not(:has(.modal-backdrop:is(.active,.open))) #game-zoom {
    display:block; position:fixed; bottom:0; right:0; z-index:500;
    color:white; background:#161616; border:2px solid white; padding:0 12px;
    font:bold 14px system-ui; height:44px; cursor:pointer;
  }
  body.detail:not(:has(.modal-backdrop:is(.active,.open))) { overflow:auto; align-items:safe center; justify-content:safe center }
  body.detail:not(:has(.modal-backdrop:is(.active,.open))) :is(#viewport-wrap,#amuslate-viewport) {
    transform:none!important; zoom:var(--detail); margin:0 100px 48px 0;
  }
}
`;
