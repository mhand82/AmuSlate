import {fresh,configure,restoreLinks,view,act,regions} from './engine.mjs'
const alphabet='ABCDEFGHJKLMNPQRSTUVWXYZ23456789'
const makeCode=()=>Array.from(crypto.getRandomValues(new Uint8Array(8)),x=>alphabet[x%32]).join('')
export async function exchange(body,db){
 const {op,region,distance,o,rev}=body
 const code=op==='host'?makeCode():body.code
 if(typeof code!=='string'||!/^[A-Z2-9]{8}$/.test(code))throw Error('Enter the eight-character room code.')
 const seat=i=>({code,i})
 if(op==='host'){
  const state={region:Number.isInteger(region)&&regions[region]?region:0,distance:[8,20,40].includes(distance)?distance:8}
  const row=await db(code,'host',0,state)
  if(!row)throw Error('Could not open another room. Rejoin an existing one.')
  return seat(0)
 }
 for(let attempt=0;attempt<4;attempt++){
  const row=await db(code,'open')
  if(!row)throw Error('Room unavailable. Check the code or start a new trip.')
  const {state,version,seat:i}=row
  if(op==='join'){
   if(i>=0)return seat(i)
   state.g=configure(fresh(['Kevin Trotter','Dean Trotter'],1,[0,0],state.region,state.distance))
   state.revs=[1,1]
   if(await db(code,'save',version,state))return seat(1)
   continue
  }
  if(i<0||body.i!==i||!['act','poll'].includes(op))throw Error('Sign in with the account that joined this room.')
  const {g,revs}=state
  if(!g)return {rev:0}
  restoreLinks(g)
  if(op==='act'&&rev===revs[i]){
   const before=JSON.stringify(view(g,1-i))
   if(!act(g,i,o))throw Error('This turn has changed. Reconnect to refresh it.')
   revs[i]++
   if(before!==JSON.stringify(view(g,1-i)))revs[1-i]++
   if(!await db(code,'save',version,state))continue
  }
  return rev===revs[i]?{rev}:{rev:revs[i],v:view(g,i)}
 }
 throw Error('The other player just moved. Reconnect to refresh.')
}
