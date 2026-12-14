// Public before login. Setup requires an unexpired, single-use, 256-bit invitation.
// The browser can only queue a request. The authenticated mail worker alone
// can redeem a short-lived dispatch ticket, and only for the registered address.
const origin = 'https://amuslate-beta.amuslate-preview.pages.dev';
const headers = {
  'Access-Control-Allow-Origin': origin, 'Access-Control-Allow-Headers': 'content-type, apikey',
  'Access-Control-Allow-Methods': 'POST, OPTIONS', 'Cache-Control': 'no-store',
  'Content-Type': 'application/json',
};
const reply = (status:number) => new Response('{}', {status,headers});
const service = Deno.env.get('SUPABASE_SERVICE_ROLE_KEY')!;
const base = Deno.env.get('SUPABASE_URL')!;
function post(path:string,data:object) {
  return fetch(base + path,{method:'POST',redirect:'error',signal:AbortSignal.timeout(8000),
    headers:{apikey:service,Authorization:'Bearer '+service,'Content-Type':'application/json'},
    body:JSON.stringify(data)});
}
const mailer='https://amuslate-beta-reset.mhand82.workers.dev/dispatch';
// SHA-256 fingerprint of the Worker secret. No service key is shared.
const fingerprint='a8314a2c677669a9fb4648edc95a7a55202a3479020a3a1433528e26f4535079';
async function hash(text:string) {
  const bytes=await crypto.subtle.digest('SHA-256',new TextEncoder().encode(text));
  return Array.from(new Uint8Array(bytes),b=>b.toString(16).padStart(2,'0')).join('');
}
async function deliver(ticket:string,p_digest:string) {
  try {
    const result=await fetch(mailer,{method:'POST',redirect:'error',signal:AbortSignal.timeout(25000),
      headers:{'Content-Type':'text/plain'},body:ticket});
    if(result.status===204) await post('/rest/v1/rpc/accept_beta_email',{p_digest});
  } catch { /* Retain the private manual request on any delivery failure. */ }
}
async function dispatch(req:Request) {
  try {
    if(req.method!=='POST'||await hash(req.headers.get('x-mailer-key')??'')!==fingerprint) return reply(403);
    const {action,ticket}=await req.json();
    if(action!=='dispatch'||typeof ticket!=='string'||!/^[0-9a-f]{64}$/.test(ticket)) return reply(400);
    const claim=await post('/rest/v1/rpc/take_beta_email',{p_digest:await hash(ticket)});
    if(!claim.ok) return reply(503);
    const address=await claim.json();
    if(!address || typeof address!=='string') return reply(403);
    const generated=await post('/auth/v1/admin/generate_link',{type:'recovery',email:address});
    if(!generated.ok) return reply(503);
    const grant=await generated.json();
    if(grant.email?.toLowerCase()!==address||!grant.hashed_token) return reply(503);
    return Response.json({address,token:grant.hashed_token},{headers:{'Cache-Control':'no-store'}});
  } catch {return reply(503);}
}
Deno.serve(async req=>{
  if(req.headers.has('x-mailer-key')) return dispatch(req);
  if(req.headers.get('origin')!==origin) return reply(403);
  if(req.method==='OPTIONS') return reply(200);
  if(req.method!=='POST'||!req.headers.get('content-type')?.startsWith('application/json')) return reply(400);
  try {
    const data=await req.json();
    if(data.action==='request' && typeof data.email==='string' && data.email.length<=254){
      const ticket=(crypto.randomUUID()+crypto.randomUUID()).replaceAll('-','');
      const p_digest=await hash(ticket);
      const queued=await post('/rest/v1/rpc/queue_beta_email',{p_email:data.email,p_digest});
      if(!queued.ok) return reply(503);
      if(await queued.json()===true) EdgeRuntime.waitUntil(deliver(ticket,p_digest));
      return reply(202);
    }
    if(data.action!=='activate'||typeof data.token!=='string'||!/^v2_[0-9a-f]{64}$/.test(data.token)
        ||typeof data.password!=='string'||data.password.length<8||data.password.length>256) return reply(400);
    const bytes=await crypto.subtle.digest('SHA-256',new TextEncoder().encode(data.token));
    const digest=Array.from(new Uint8Array(bytes),b=>b.toString(16).padStart(2,'0')).join('');
    const claim=await post('/rest/v1/rpc/claim_beta_activation',{p_digest:digest});
    if(!claim.ok) return reply(503);
    const email=await claim.json();
    if(typeof email!=='string'||!email) return reply(410);
    // Create only. Never update an existing user or accept the address from the browser.
    const created=await post('/auth/v1/admin/users',{email,email_confirm:true,password:data.password});
    return reply(created.ok?201:409);
  } catch { return reply(503); }
});
