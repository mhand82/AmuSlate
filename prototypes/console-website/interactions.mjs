import assert from 'node:assert/strict';
const root='http://127.0.0.1:18742';
const tabs=await (await fetch('http://127.0.0.1:19842/json/list')).json();
const ws=new WebSocket(tabs.find(t=>t.url.includes('18742')).webSocketDebuggerUrl);
await new Promise(r=>ws.onopen=r);
let seq=0, errors=[];
const pending=new Map();
ws.onmessage=({data})=>{
 const m=JSON.parse(data);
 if(m.method==='Runtime.exceptionThrown') errors.push(m.params.exceptionDetails.exception?.description??m.params.exceptionDetails.text);
 if(m.method==='Network.responseReceived' && m.params.response.status>=400) errors.push(m.params.response.url+' '+m.params.response.status);
 if(pending.has(m.id)){pending.get(m.id)(m.result);pending.delete(m.id);}
};
function send(method,params={}){const id=++seq;return new Promise(r=>{pending.set(id,r);ws.send(JSON.stringify({id,method,params}));});}
async function ev(expression){const x=await send('Runtime.evaluate',{expression,returnByValue:true});if(x.exceptionDetails)throw Error(x.exceptionDetails.text);return x.result.value;}
async function ready(url){for(let i=0;i<100;i++){if(await ev('location.href')===url && await ev('document.readyState')==='complete')return;await new Promise(r=>setTimeout(r,40));}throw Error('load timeout '+url);}
await send('Runtime.enable'); await send('Network.enable');
const library=root+'/player.html';
await send('Page.navigate',{url:library});await ready(library);
const urls=await ev("[...document.querySelectorAll('.game-shelf a')].map(a=>a.href)");
assert.equal(new Set(urls).size,29);
const actions=[
 'ROLL DICE','.csq:has(.piece.d)','.sq:nth-child(49)','.c4-cell','.dab-h','.go-pt','.gom-pt','.osq.valid','.ttt-cell',
 'DEAL','DRAW / PASS','HIDE / PEEK','+ QTY','SHUFFLE','HIDE / PEEK','ROLL TWIN DICE','.p10-back','DRAW TILE','.rtile','ROLL DIE','HIDE / PEEK','+20','DRAW CARD','ROLL DICE',
 '.kb-k','#stock-pile','Smart Hint','#ws-stock','Q'
];
let failures=0;
for(const [i,url] of urls.entries()){
 try {
 errors=[];
 await ev('document.querySelector("a[href="+CSS.escape('+JSON.stringify(url.slice(library.lastIndexOf('/')+1))+')+"]").click()');
 await ready(url);
 await ev(`[...document.querySelectorAll('button')].find(b=>b.offsetWidth && /^(start match|start puzzle|deal solitaire|deal puzzle|start crossword|start sudoku|start wordle)$/i.test(b.textContent.trim()))?.click()`);
 const change=await ev(`(()=>{
 const action=${JSON.stringify(actions[i])};
 const byName=[...document.querySelectorAll('button')].find(b=>b.offsetWidth && !b.disabled && (b.textContent.trim()===action||b.textContent.trim().startsWith(action)));
 const target=/^[.#]/.test(action)?document.querySelector(action):byName;
 if(!target)return 'missing';
 const before=document.body.innerHTML;
 target.click(); if(action===".rtile") document.querySelectorAll(".sq")[112].click();
 if(document.querySelector('.sq.hint,.csq.hint')) document.querySelector('.sq.hint,.csq.hint').click();
 return before!==document.body.innerHTML;
 })()`);
 await new Promise(r=>setTimeout(r,580));
 assert.deepEqual(errors,[]);
 assert.equal(change,true);
 console.log('PASS',url.split('/').pop(),actions[i]);
 }catch(e){failures++;console.log('FAIL',url.split('/').pop(),e.message);}
 await send('Page.navigate',{url:library});await ready(library);
}
ws.close();
assert.equal(failures,0);


