import test from 'node:test';
import assert from 'node:assert/strict';
import { readFileSync } from 'node:fs';
import { runInNewContext } from 'node:vm';
const html = readFileSync(new URL('../src/assets/games/moonshine-trail.html',import.meta.url),'utf8');
const engine = html.split('<script>')[1].split('function scene(')[0];
test('Moonshine fits its budget and keeps county decisions private until both sides commit',()=>{
  assert.ok(Buffer.byteLength(html) <= 280000);
  runInNewContext(engine + `
    assert.ok(articles.length>=150);
    for(let a of [0,1,2]) for(let b of [0,1,2]){
      let g=configure(fresh(['A','B'],1,[0,0]));
      g.world.current=0;
      townPrompt(g,'townA');
      assert.equal(view(g,1).event,null);
      assert(act(g,0,a));
      assert.equal(view(g,1).world.vote,undefined);
      assert.equal(view(g,1).world.records.length,0);
      assert.equal(view(g,1).event.town,'townB');
      assert(act(g,1,b));
      assert.equal(view(g,0).world.records.length,1);
      assert.equal(g.bridge,a&&b?1:0);
      let resumed=JSON.parse(JSON.stringify(g));
      restoreLinks(resumed);
      assert.equal(resumed.world.districts[0],resumed.world.county.towns[g.route[0]]);
    }`,{assert});
});
test('all nine practice booths have reachable endings',()=>{
  runInNewContext(engine + `
    assert.equal(attractions.length,9);
    for(let i=0;i<9;i++){
      let g={practice:true,world:{played:[[],[]]}};
      beginFair(g,0,i);
      for(let move=0;!g.done;move++){
        assert(move<10);
        fairMove(g,g.event.opts.findIndex(a=>!a[2]));
      }
      assert.equal(g.done.n,i);
    }`,{assert});
});

test('Each player gets a private introduction and can review orders without taking a turn',()=>{
 const app={style:{},addEventListener(){}};
 runInNewContext(html.split('<script>')[1].split('</script>')[0]+`
 for(let area=0;area<regions.length;area++){
  g=configure(fresh(['Runner','Marshal'],1,[0,0],area,8))
  mode=2
  for(seat of [0,1]){
   v=view(g,seat)
   const before=JSON.stringify(v)
   play()
   assert.equal(screen,'brief')
   assert.ok(app.innerHTML.includes(site(v,8)[0]))
   assert.ok(app.innerHTML.includes(seat?'Plan patrol':'Plan run'))
   takeRoad()
   assert.equal(screen,'play')
   for(let k=0;k<4;k++)for(let j=0;j<choices[seat][k].length;j++){
    draft[k]=j
    explain=k
    play()
    assert.ok(app.innerHTML.includes(orderHelp(k)))
   }
   assert.equal(JSON.stringify(v),before)
  }
 }`,{assert,document:{getElementById:()=>app},innerWidth:800,innerHeight:480,location:{pathname:'/assets/games/'},setInterval(){}})
})

test('Crew advice distinguishes reports from proof and never locks orders or leaks a private choice',()=>{
 const app={style:{},addEventListener(){}};
 runInNewContext(html.split('<script>')[1].split('</script>')[0]+`
 g=configure(fresh(['Ruby','Isaac'],1,[0,0]))
 mode=2
 seat=1
 v=view(g,seat)
 assert.match(tipLine(),/No fresh tracks/)
 for(const cash of [0,14,20,25])for(const fuel of [0,90]){
   v.s.cash=cash
   v.s.fuel=fuel
   for(let j=0;j<3;j++){
    consult(j)
    draftPlan(j)
    assert.ok(valid(g,seat,draft))
    assert.deepEqual(g.orders,[])
   }
 }
 v.intel.unshift([1,2,false])
 assert.match(tipLine(),/decoy/)
 v.logs.unshift('1 · Witness discredited.')
 assert.equal(evidence(),null)
 v.intel.unshift([1,1,true])
 assert.match(tipLine(),/Ridge Trail confirmed/)
 rememberMove([1,1,1,0])
 v.s.lead+=18
 assert.ok(changes().includes('lead +18'))
 seat=0
 v=view(g,seat)
 assert.equal(notebook().last,undefined)
 assert.equal(evidence(),null)
 v.s.jugs=3
 assert.match(counsel({key:'checkpoint',opts:[['Bluff'],['Bribe'],['Dash'],['Dump']]})[3][1],/lose the run/)
 `,{assert,document:{getElementById:()=>app},innerWidth:800,innerHeight:480,location:{pathname:'/assets/games/'},setInterval(){}})
})
