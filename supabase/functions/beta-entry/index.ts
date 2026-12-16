import { createRemoteJWKSet, jwtVerify, decodeJwt } from 'npm:jose@6.3.1';

const issuer = 'https://small-snow-ad6d.cloudflareaccess.com';
const audience = '139bcc184d4a8c2cf052f0a1dfd068aeb989337255e8ca3a01298e0c2257858f';
const keys = createRemoteJWKSet(new URL(issuer + '/cdn-cgi/access/certs'));
const base = Deno.env.get('SUPABASE_URL')!;
const service = Deno.env.get('SUPABASE_SERVICE_ROLE_KEY')!;
const reply = (status:number, body:object = {}) =>
  Response.json(body, {status,headers:{'Cache-Control':'private, no-store'}});

function backend(path:string, data?:object, bearer=service) {
  return fetch(base + path, {
    method:data ? 'POST' : 'GET', redirect:'error', signal:AbortSignal.timeout(7000),
    headers:{apikey:service, Authorization:'Bearer '+bearer, 'Content-Type':'application/json'},
    body:data && JSON.stringify(data)
  });
}

// Pre-login endpoint. Trust only the signed Access application assertion, never a supplied email.
Deno.serve(async req => {
  if (req.method !== 'POST') return reply(405);
  let email:string;
  try {
    const {payload} = await jwtVerify(req.headers.get('x-beta-assertion') || '',keys,{
      issuer,audience,algorithms:['RS256'],requiredClaims:['exp','email','sub']
    });
    if (payload.type !== 'app' || typeof payload.email !== 'string') return reply(403);
    email = payload.email.trim().toLowerCase();
  } catch { return reply(403); }
  try {
    const {action,access,password} = await req.json();
    if (!['status','create','verify'].includes(action)) return reply(400);
    let user=null, session=null;
    if (action==='verify') {
      if (typeof access!=='string' || !access) return reply(401);
      const check = await backend('/auth/v1/user',undefined,access);
      if (!check.ok) return reply(check.status>=500 ? 503 : 401);
      const identity=await check.json();
      if (!identity.id || identity.email?.toLowerCase()!==email) return reply(403);
      // Auth has checked this exact token. Also require the session to still exist after logout.
      user=identity.id;
      session=decodeJwt(access).session_id;
      if (typeof session!=='string') return reply(401);
    }
    const lookup=await backend('/rest/v1/rpc/beta_entry',{p_email:email,p_user:user,p_session:session});
    if (!lookup.ok) return reply(503);
    const state=await lookup.json();
    if (state==='blocked') return reply(403);
    if (action==='verify') return state==='ready' ? reply(200,{state}) : reply(401);
    if (action==='status') return reply(200,{email,state});
    if (state!=='create') return reply(409);
    if (typeof password!=='string' || password.length<8 || password.length>256) return reply(400);
    // Create only. Never change the password of an existing account.
    const created=await backend('/auth/v1/admin/users',{email,email_confirm:true,password});
    return reply(created.ok ? 201 : created.status===422 ? 422 : 503);
  } catch { return reply(503); }
});
