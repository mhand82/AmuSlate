// Public before login. Setup requires an unexpired, single-use, 256-bit invitation.
// The other operation only queues a request. It cannot issue reset credentials.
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
Deno.serve(async req=>{
  if(req.headers.get('origin')!==origin) return reply(403);
  if(req.method==='OPTIONS') return reply(200);
  if(req.method!=='POST'||!req.headers.get('content-type')?.startsWith('application/json')) return reply(400);
  try {
    const data=await req.json();
    if(data.action==='request' && typeof data.email==='string' && data.email.length<=254){
      const queued=await post('/rest/v1/rpc/request_beta_reset',{p_email:data.email});
      return reply(queued.ok?202:503);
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
