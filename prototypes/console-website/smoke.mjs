import assert from 'node:assert/strict';
const tabs = await (await fetch('http://127.0.0.1:19842/json/list')).json();
const ws = new WebSocket(tabs.find(t => t.url.includes('18742')).webSocketDebuggerUrl);
await new Promise(resolve => ws.onopen = resolve);
let id = 0;
async function evaluate(expression) {
  const request = ++id;
  const result = new Promise(resolve => {
    ws.onmessage = ({data}) => {
      const msg = JSON.parse(data);
      if (msg.id === request) resolve(msg.result.result.value);
    };
  });
  ws.send(JSON.stringify({id:request,method:'Runtime.evaluate',params:{expression,returnByValue:true}}));
  return result;
}
const status = await evaluate(`[0,3,1,4,2].forEach(i=>document.querySelectorAll('[data-cell]')[i].click());document.querySelector('#game-status').textContent`);
console.log(status);
assert.match(status,/w[io]n/i);
await evaluate("document.querySelector('[href*=console-tour]').click()");
await new Promise(r=>setTimeout(r,600));
const boot = await evaluate("document.body.innerText");
assert.match(boot,/ENTER MAIN MENU/i);
await evaluate("[...document.querySelectorAll('button')].find(b=>/ENTER MAIN MENU/i.test(b.textContent)).click()");
await new Promise(r=>setTimeout(r,500));
assert.match(await evaluate("document.body.innerText"),/FAVORITES/i);
console.log('Console opening menu and launcher passed');
ws.close();
