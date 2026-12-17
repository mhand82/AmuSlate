const {chromium}=require('playwright'),assert=require('node:assert/strict');
(async()=>{let b=await chromium.launch({channel:'chrome'});try{let p=await b.newPage({viewport:{width:800,height:480},hasTouch:true});let errors=[];p.on('pageerror',e=>{errors.push(e.message);console.error(e.message)});await p.goto(require('url').pathToFileURL(require('path').resolve(__dirname,'Game.html')).href);
const tap=async s=>p.getByRole('button',{name:s,exact:true}).tap({timeout:1800});
const shot=async name=>p.screenshot({path:require('path').join(__dirname,name+'.png')});
await tap('4 players');await tap('Classic Syndicate');
await p.locator('aside .piece').first().tap()
await shot('Aliases')
await p.locator('.paper .piece').filter({hasText:'Cigar'}).tap()
await tap('Start game');await p.reload()
assert.equal(await p.evaluate(()=>me().name),'Cigar')
await p.evaluate(()=>{count=4;mode=1;picks=pieces.slice();start()})
await p.evaluate(()=>{Math.random=()=>.8});
await tap('Phone');await tap('Missions');await tap('Joint heist · invite a rival');await tap('Martini');await tap('Accept & roll');
assert.equal(await p.evaluate(()=>g.phase),'split');
await p.reload();await tap('Keep it all · +3 ★');
assert.deepEqual(await p.evaluate(()=>[me().cash,me().stars,g.players[1].stars,g.used]),[1860,3,1,true]);
await tap('Continue');await p.evaluate(()=>{Math.random=()=>0});await tap('Roll dice');await tap('Try to escape');
assert.equal(await p.evaluate(()=>me().jail),true);await tap('End turn');
await p.evaluate(()=>{g.phase='landing';me().pos=1;g.event=0;play()});await tap('Buy · $100');await tap('End turn');
await p.evaluate(()=>{g.phase='landing';me().pos=1;play()});await tap('Offer $150 to buy');await p.reload();await tap('Sell for $150');
assert.deepEqual(await p.evaluate(()=>[g.players[1].cash,me().cash,g.lots[1].owner]),[1550,1350,2]);
await p.evaluate(()=>{g.phase='ready';g.lots[3]={owner:2,level:0};play()});await p.locator('[data-id="1"]').tap();await tap('Front $100 · +$95 · +2 ★');
assert.equal(await p.evaluate(()=>rent(tiles[1])),145);

console.log('target checks passed');
await p.evaluate(()=>{g.lots[9]={owner:3,level:0};g.phase='landing';me().pos=9;Math.random=()=>.99;play()});
await tap('Hostile takeover');await tap('Attempt takeover');
assert.equal(await p.evaluate(()=>g.lots[9].owner),2);
await p.evaluate(()=>{
 count=4;mode=1;start();g.round=10
 g.players.forEach((q,i)=>Object.assign(q,{pos:[2,11,17,26][i],cash:[1840,920,1350,740][i],stars:[3,1,4,2][i],car:[2,1,0,2][i]}))
 for(const [id,owner,level] of [[1,1,1],[3,1,2],[5,0,2],[8,0,1],[9,3,2],[11,3,0],[12,1,0],[15,2,1],[17,2,2],[19,0,1],[22,3,0],[23,2,2],[25,0,2],[27,0,1]])g.lots[id]={owner,level}
 play()
})
await shot('Match')
await p.locator('[data-id="5"]').tap()
await shot('File')
await p.evaluate(()=>{me().pos=6;g.roll='3 + 1';g.steps=4;g.event=1;g.phase='landing';play()})
await shot('Scandal')
assert.equal(await p.locator('.hand svg').count(),2)
await p.evaluate(()=>{me().pos=2;g.event=1;play()})
await shot('Hustle')
await p.evaluate(()=>{g.phase='over';play()});await shot('Final')
await p.evaluate(()=>localStorage.clear());await p.reload();
await tap('Start game');
console.log(await p.evaluate(()=>{
const bad=new Set(),check=()=>{for(const e of document.querySelectorAll('aside,.paper,.tile,.name,button,.box,.band'))if(e.scrollHeight>e.clientHeight+1||e.scrollWidth>e.clientWidth+1)bad.add(e.className+' '+e.innerText.slice(0,24))};
count=4;start();
for(let t of tiles){
 g.players.forEach(p=>p.pos=t.id);
 g.phase='ready';play();check();if(document.querySelectorAll('.active .pawns svg').length!==4)throw Error('missing piece');
 for(g.event=0;g.event<4;g.event++){g.phase='landing';play();check()}g.event=2;
 if(t.price){g.lots[t.id]={owner:1,level:0};play();check();g.phase='offer';play();check();lot(t).owner=0;lot(t).level=2;g.phase='ready';play();check();lot(t).level=0;g.phase='ready';play();inspect(t);check()}
}
for(let i=0;i<6;i++){rules(i);check()}
for(let f of [menu,garage,phone,missions,rivals,standings,()=>empire(0),results]){f();check()}
for(mode=0;mode<4;mode++){setup();check()}
if(bad.size)throw Error([...bad].join());return 'Layout passed'
}));
await p.evaluate(()=>localStorage.clear());await p.reload();
await tap('Start game');
console.log(await p.evaluate(()=>{
 let turns=0,seen=new Set(),bad=new Set();
 const click=(regex)=>{const el=[...document.querySelectorAll('button:enabled')].find(e=>regex.test(e.textContent));if(!el)throw Error(g.phase+' '+regex+' '+document.querySelector('main').innerText);el.click()};
 let seed=256;Math.random=()=>((seed=seed*16807%2147483647)/2147483647);
 for(mode=0;mode<4;mode++)for(count=2;count<=4;count++){
 start();let k=0;
 while(g.phase!=='over'){
 if(++k>600)throw Error('stuck '+g.phase)
 for(let e of document.querySelectorAll('.paper,aside,.tile.active,button'))if(e.scrollHeight>e.clientHeight+1||e.scrollWidth>e.clientWidth+1)bad.add(e.className+e.innerText.slice(0,24))
 if(g.players.some(p=>p.cash<0||p.stars>4||!Number.isFinite(p.cash)))throw Error('invalid player');
 seen.add(g.phase)
 if(g.phase==='ready'){
 if(mode===3&&g.round===4){click(/^Menu$/);click(/Finish free/);click(/Publish/);continue}
 if(!g.used){
 let r=die();
 if(r===1&&me().cash>250){click(/^Garage$/);click(me().car===1?/V8 Coupe/:/Motorbike/);continue}
 if(r<=3){click(/^Phone$/);click(/^Missions$/);click(r===1?/Joint/:r===2?/Bank heist/:/Street race/);if(r===1)click(new RegExp('^'+g.players[(g.i+1)%count].name+'$'));continue}
 }
 click(/^Roll dice$/)
 }else if(g.phase==='done'){turns++;click(/^End turn$/)}
 else {let choices=[...document.querySelectorAll('.paper button:enabled')];choices[Math.floor(Math.random()*choices.length)].click()}
 }
 }
 if(bad.size)throw Error([...bad].join());return {turns,seen:[...seen],bad:[...bad]}
}));
assert.deepEqual(errors,[])}finally{await b.close()}})()

