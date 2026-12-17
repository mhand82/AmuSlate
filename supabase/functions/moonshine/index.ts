import {exchange} from './rooms.mjs'
import {decodeJwt} from 'npm:jose@6.3.1'
const base=Deno.env.get('SUPABASE_URL')!
const service=Deno.env.get('SUPABASE_SERVICE_ROLE_KEY')!
const reply=(status:number,data:object)=>Response.json(data,{status,headers:{'Cache-Control':'no-store'}})
Deno.serve(async req=>{
 const access=req.headers.get('Authorization')?.match(/^Bearer ([\w.-]{1,3500})$/)?.[1]
 const assertion=req.headers.get('x-beta-assertion')
 if(req.method!=='POST'||!access||!assertion)return reply(401,{error:'Sign in to the beta first.'})
 try{
  const raw=await req.text()
  if(raw.length>1024)return reply(400,{error:'Invalid move.'})
  // The existing gate validates both signed credentials, their matching identity and active session.
  const gate=await fetch(base+'/functions/v1/beta-entry',{method:'POST',redirect:'error',
   headers:{'Content-Type':'application/json','x-beta-assertion':assertion},
   body:JSON.stringify({action:'verify',access})})
  if(!gate.ok||(await gate.json()).state!=='ready')return reply(401,{error:'Sign in to the beta again, then rejoin.'})
  const actor=decodeJwt(access).sub
  if(!actor)return reply(403,{error:'Account unavailable.'})
  async function db(code:string,op:string,version=0,state=null){
   const res=await fetch(base+'/rest/v1/rpc/trail_room',{method:'POST',redirect:'error',
    headers:{apikey:service,Authorization:'Bearer '+service,'Content-Type':'application/json'},
    body:JSON.stringify({p_actor:actor,p_code:code,p_op:op,p_version:version,p_state:state})})
   if(!res.ok)throw Error('Room storage unavailable.')
   return res.json()
  }
  try{return reply(200,await exchange(JSON.parse(raw),db))}
  catch(e){return reply(400,{error:e instanceof Error&&e.constructor===Error?e.message:'Invalid room request.'})}
 }catch{return reply(503,{error:'Room service unavailable. Reconnect shortly.'})}
})
