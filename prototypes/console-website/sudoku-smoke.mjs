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
await evaluate("document.querySelector('[href*=sudoku]').click()");
await new Promise(r=>setTimeout(r,600));
await evaluate("document.querySelector('[onclick=\"startSudoku()\"]').click()");
assert.equal(await evaluate("document.querySelectorAll('.num-btn').length"),9);
await evaluate("document.querySelector('#btn-notes').click()");
assert.match(await evaluate("document.querySelector('#btn-notes').textContent"),/ON/i);
console.log('Player link, puzzle start, nine digit keys and notes toggle passed');
ws.close();
