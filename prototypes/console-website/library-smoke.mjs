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
for(const url of urls){
 errors=[];await ev('document.querySelector("a[href="+CSS.escape('+JSON.stringify(url.slice(library.lastIndexOf('/')+1))+')+"]").click()');await ready(url);
 await ev(`[...document.querySelectorAll('button')].find(b=>b.offsetWidth && /^(start match|deal solitaire|deal puzzle|start crossword|start sudoku|start wordle)$/i.test(b.textContent.trim()))?.click()`);
 console.log(url.split('/').pop(),JSON.stringify(await ev(`[...document.querySelectorAll('button')].filter(b=>b.offsetWidth&&!b.disabled).map(b=>b.textContent.trim()).slice(0,18)`)),errors.join(' ').slice(0,260));
 await send('Page.navigate',{url:library});await ready(library);
}
ws.close();
