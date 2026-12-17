const {chromium}=require('playwright');
(async()=>{const b=await chromium.launch({channel:'chrome'});try{
const p=await b.newPage({viewport:{width:800,height:480},hasTouch:true});p.on('pageerror',console.error)
await p.goto(require('url').pathToFileURL(require('path').join(__dirname,'Game.html')).href)
await p.getByText('4',{exact:true}).tap({timeout:2000})
await p.locator('.pieces button').first().tap()
await p.locator('.pick.selected').waitFor()
await p.locator('#hub .pick').filter({hasText:'Bulldog'}).tap()
await p.getByText('Start game').tap({timeout:2000})
await p.reload()
if(!await p.evaluate(()=>me().name==='Bulldog'&&new Set(g.p.map(p=>p.token)).size===4))throw Error('token selection')
await p.evaluate(()=>{picks=[0,1,6,5];start()})
await p.screenshot({path:require('path').join(__dirname,'Board.png')})
const snap=async name=>p.screenshot({path:require('path').join(__dirname,name+'.png')})
await p.evaluate(()=>{
 num=4;start();g.round=9;g.p.forEach((p,i)=>{p.pos=[3,12,23,30][i];p.cash=[940,780,620,550][i];p.shares=i%3})
 for(const [i,id,level] of [[1,1,1],[2,1,2],[4,2,0],[5,0,2],[7,0,1],[9,3,0],[13,2,1],[14,2,3],[17,0,3],[18,0,2],[20,0,0],[22,2,0],[25,3,1],[26,3,3],[28,1,0],[29,1,0],[31,1,2]])g.assets[i]={id,level,loan:false}
 draw()
})
await snap('Midgame')
await p.evaluate(()=>info(map[17]))
await p.getByText('View deed',{exact:true}).tap({timeout:2000})
await snap('Deed')
if(!await p.evaluate(()=>hub.innerText.includes('$269')&&hub.innerText.includes('$130')))throw Error('Deed schedule')
await p.evaluate(()=>{g.roll=[5,4];phase('route')})
await snap('Dice')
if(await p.locator('.rolls svg').count()!==2)throw Error('Dice')
await p.evaluate(()=>{setup();pickPiece(0)})
await snap('Pieces')
await p.evaluate(()=>{num=3;start()})
await p.getByText('Roll dice',{exact:true}).tap()
const routeText=await p.locator('#hub').innerText()
await p.reload()
if(routeText!==await p.locator('#hub').innerText())throw Error('Route save failed')
console.log(await p.evaluate(()=>{
const bad=new Set(),check=()=>{for(const e of document.querySelectorAll('#hub,aside,button'))if(e.scrollWidth>e.clientWidth+1||e.scrollHeight>e.clientHeight+1)bad.add(e.innerText.slice(0,35))}
const assert=(x,s)=>{if(!x)throw Error(s)}
const tap=pattern=>{let el=[...document.querySelectorAll('#hub button:enabled,aside button:enabled')].find(e=>pattern.test(e.innerText));assert(el,String(pattern)+' '+hub.innerText);el.click()}
num=4;start()
for(const t of map){g.p.forEach(p=>p.pos=t.i);g.event=4;phase('land');check();if(t.lot){g.assets[t.i]={id:0,level:t.transit?0:2,loan:false};phase('ready');info(t);check();if(t.i===1&&document.querySelector('.here .cluster')?.children.length!==4)throw Error('Four tokens');certificate(t,back());check()}}
pages.forEach((_,i)=>{rules(i);check()})
start();g.assets[1]={id:0,level:0,loan:false};g.assets[2]={id:1,level:0,loan:false};draw();tap(/^Trade$/);tap(/^Crown/);tap(/^No deed/);tap(/^Birch/);tap(/^Pay .100/);tap(/^Make offer/);tap(/^Accept/);
assert(me().cash===1000&&pairs(me())===1,'trade')
info(map[1]);tap(/^Build/);assert(rent(map[1])===95,'build');tap(/^Sell/);tap(/^Mortgage/);assert(rent(map[1])===0,'loan');tap(/^Redeem/);assert(rent(map[1])===40,'redeem')
me().cash=0;bill(200,1);for(let i of [1,2]){info(map[i]);tap(/^Mortgage/);tap(/^Back/)}tap(/^Declare/);tap(/^Withdraw/);assert(g.p[0].out&&g.turn===1,'bankruptcy')
let turns=0,moves=0,seed=17;Math.random=()=>((seed=seed*16807%2147483647)/2147483647)
for(num=2;num<=4;num++)for(rounds of [8,14,0]){
 start();let k=0
 while(g.phase!=='end'){
 if(++k>3500)throw Error('loop '+g.phase+' '+g.round)
 if(k%5===0)check()
 if(g.phase==='ready'){turns++;tap(/^Roll dice/)}
 else if(g.phase==='done'){tap(/^(End turn|Pay dues)/);moves++}
 else if(g.phase==='debt'){
 if(me().cash>=g.due.n)settle()
 else if(holds(me()).some(clear)){info(holds(me()).find(clear));tap(/^Mortgage/);tap(/^Back/)}
 else if(me().shares)tap(/^Sell shares/)
 else{tap(/^Declare/);tap(/^Withdraw/)}
 }else{
 let a=[...hub.querySelectorAll('button:enabled')];assert(a.length,'no action');a[Math.floor(Math.random()*a.length)].click()
 }
 assert(g.p.every(p=>p.cash>=0&&Number.isFinite(p.cash)),'cash')
 }
}
assert(!bad.size,[...bad].join());return {turns,moves,bad:[...bad]}
}))
}finally{await b.close()}})()


