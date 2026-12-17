import {test} from 'node:test'
import assert from 'node:assert/strict'
import './extract.mjs'
const {exchange}=await import('./rooms.mjs')
function mock(){
 let row
 return user=>async(code,op,version,state)=>{
  if(op==='host')row={code,players:[user],state,version:1}
  if(code!==row.code||(!row.players.includes(user)&&row.players.length>1))return null
  if(op==='save'){
   if(version!==row.version)return null
   if(!row.players.includes(user))row.players.push(user)
   row.state=state
   row.version++
  }
  return JSON.parse(JSON.stringify({state:row.state,seat:row.players.indexOf(user),version:row.version}))
 }
}
test('two accounts, simultaneous orders, seat recovery, stale input and private choices',async()=>{
 const db=mock()
 const a=await exchange({op:'host'},db(0))
 const b=await exchange({...a,op:'join'},db(1))
 assert.equal(a.i,0)
 assert.equal(b.i,1)
 assert.deepEqual(await exchange({...b,op:'join'},db(0)),a)
 await assert.rejects(exchange({...b,op:'join'},db(2)))
 await assert.rejects(exchange({...a,op:'poll'},db(1)))
 const poll=room=>exchange({...room,op:'poll'},db(room.i))
 const move=(room,rev,o)=>exchange({...room,op:'act',rev,o},db(room.i))
 await Promise.all([move(a,1,[1,1,0,0]),move(b,1,[0,0,2,0])])
 let prev=await poll(a)
 assert.deepEqual(prev.v.names,['Bootlegger','Revenuer'])
 assert.match(prev.v.world.paper.at(-1).body,/Kevin Trotter.*Dean Trotter/)
 await move(a,1,[1,1,0,0])
 assert.deepEqual(await poll(a),prev)
 for(let k=0;k<20;k++){
  const views=await Promise.all([poll(a),poll(b)])
  const i=views.findIndex(x=>x.v.event)
  assert.notEqual(i,-1)
  const {v,rev}=views[i]
  if(v.event.key==='kin'){
   assert.equal(i,0)
   await move(a,rev,0)
   const next=await poll(b)
   assert.equal(next.v.event.key,'kin')
   assert.equal(next.v.kinVote,undefined)
   assert.equal(next.v.orders,undefined)
   assert.equal(next.v.world.records.length,0)
   await move(b,next.rev,1)
   assert.equal((await poll(a)).v.world.records[0].first,'Stayed to help')
   return
  }
  await move([a,b][i],rev,v.event.key==='checkpoint'&&i?3:v.event.opts.findIndex(x=>!x[2]))
 }
 assert.fail('shared event missing')
})
