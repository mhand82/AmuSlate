// Cloudflare Pages advanced mode. The build supplies only the public staging origin.
const backend = '__BETA_ORIGIN__';
const cookieName = '__Host-amuslate';
const common = {'Cache-Control':'private, no-store','X-Content-Type-Options':'nosniff','Referrer-Policy':'no-referrer'};
const message = (body,status=200,headers={}) => new Response(body,{status,headers:{...common,...headers}});
const redirect = location => message(null,303,{Location:location});
const publicFiles = new Set(['/assets/preview-services.json','/assets/browser-session.mjs',
  '/assets/session-fetch.mjs','/assets/beta-invite.mjs','/assets/site.css','/assets/beta.css',
  '/beta-invite','/beta-invite.html']);
const cookie = (req,name) => (req.headers.get('Cookie')||'').split(/; */)
  .find(part=>part.startsWith(name+'='))?.slice(name.length+1);

async function serve(req,env) {
  const {pathname:path,origin} = new URL(req.url);
  const assertion = req.headers.get('Cf-Access-Jwt-Assertion') || cookie(req,'CF_Authorization');
  if (!assertion) return message('Open the private Amuslate beta link to verify your email.',403);
  const check = data => fetch(backend+'/functions/v1/beta-entry',{
    method:'POST',redirect:'manual',signal:AbortSignal.timeout(15000),
    headers:{'Content-Type':'application/json','x-beta-assertion':assertion},body:JSON.stringify(data)
  });
  if (path==='/entry') {
    if (req.method!=='POST' || req.headers.get('Origin')!==origin ||
        req.headers.get('Content-Type')!=='application/json') return message(null,403);
    const {action,password}=await req.json();
    const access=req.headers.get('Authorization')?.match(/^Bearer ([\w.-]{1,3500})$/)?.[1];
    const setCookie=(token,seconds)=>({'Set-Cookie':cookieName+'='+token+'; Path=/; Max-Age='+seconds+'; HttpOnly; Secure; SameSite=Lax'});
    if (action==='logout') return message(null,204,setCookie('',0));
    if (!['status','create','verify'].includes(action)) return message(null,400);
    if (action==='verify' && !access) return message(null,401);
    const response=await check({action,access,password});
    if (response.status>=300 && response.status<400) return message(null,502);
    if (!response.ok) return message(null,response.status);
    const data=await response.json();
    if (action==='verify') return data.state==='ready' ? message(null,204,setCookie(access,3600)) : message(null,403);
    return message(JSON.stringify(data),response.status,{'Content-Type':'application/json'});
  }
  if (path==='/trail') {
    const access=cookie(req,cookieName);
    if (req.method!=='POST' || req.headers.get('Origin')!==origin ||
        req.headers.get('Content-Type')!=='application/json' || !access) return message(null,403);
    const raw=await req.text();
    if (raw.length>1024) return message(null,413);
    const result=await fetch(backend+'/functions/v1/moonshine',{
      method:'POST', redirect:'manual',signal:AbortSignal.timeout(15000),
      headers:{'Content-Type':'application/json','x-beta-assertion':assertion,Authorization:'Bearer '+access},
      body:raw
    });
    if (result.status>=300 && result.status<400) return message(null,502);
    return message(await result.text(),result.status,{'Content-Type':'application/json'});
  }
  if (!['GET','HEAD'].includes(req.method)) return message(null,405);
  if (path==='/welcome') return message(welcome,200,{'Content-Type':'text/html; charset=utf-8',
    'Content-Security-Policy':"default-src 'none'; script-src 'self'; style-src 'unsafe-inline'; connect-src 'self' "+backend+"; frame-ancestors 'none'; base-uri 'none'; form-action 'none'"});
  if (path==='/entry.mjs') return message('('+start.toString()+')().catch(()=>document.querySelector("#notice").textContent="Could not check your account. Refresh to try again.")',200,{'Content-Type':'text/javascript'});
  if (!publicFiles.has(path)) {
    const access=cookie(req,cookieName);
    if (!access) return redirect('/welcome');
    const result=await check({action:'verify',access});
    if (result.status===401 || result.status===403) return redirect('/welcome');
    if (!result.ok || (await result.json()).state!=='ready') return message('Account check unavailable. Please reload.',503);
  }
  // Existing password recovery links still use the fragment on this page.
  if (path==='/assets/beta-invite.mjs') {
    const original=await env.ASSETS.fetch(new URL(path,origin));
    if (!original.ok) return message('Unavailable',503);
    return message("if (!location.hash.startsWith('#reset=')) { location.replace('/welcome'); } else {\n"+
      await original.text()+'\n}',200,{'Content-Type':'text/javascript'});
  }
  const asset=await env.ASSETS.fetch(req);
  const out=new Response(asset.body,asset);
  out.headers.set('Cache-Control','private, no-store');
  return out;
}
export default {async fetch(req,env) {
  try {return await serve(req,env);}
  catch {return message('Cannot confirm access right now. Please reload.',503);}
}};

const welcome=`<!doctype html><html lang="en"><meta charset="utf-8">
<meta name="viewport" content="width=device-width,initial-scale=1">
<title>Join the private beta · Amuslate</title>
<style>
*{box-sizing:border-box}body{background:#f5efe1;color:#25221d;font:17px/1.45 system-ui;margin:0}
main{margin:3vh auto;padding:24px;max-width:510px}header{font-weight:800;font-size:24px;letter-spacing:-1px;border-bottom:3px solid;padding-bottom:14px}
small{float:right;letter-spacing:2px;font-size:12px;margin-top:10px}h1{line-height:1.12;letter-spacing:-1px;font-size:34px}
button,input{width:100%;padding:14px;font:inherit;border:2px solid;border-radius:8px;background:white;color:inherit}
button{font-weight:700;cursor:pointer}button:disabled{opacity:.6}form button{background:#763e26;color:white;border-color:#763e26;margin-top:16px}
a{color:inherit}#address{overflow-wrap:anywhere}#reset{border:0;background:none;text-decoration:underline;font-weight:500}
details{font-size:15px;margin-top:20px;border-top:1px solid #b6a78e;padding-top:14px}summary{cursor:pointer;font-weight:700}#show{background:none;border:none;text-decoration:underline;text-align:left;padding:9px 0;min-height:44px;font-size:15px}#notice{border-left:3px solid #763e26;padding-left:12px}h1{font:700 32px Georgia}#address{font-weight:600;font-size:15px}
</style><main><header>Amuslate <small>PRIVATE BETA</small></header>
<h1 id="title">Welcome to Amuslate</h1><p id="address"></p>
<p id="notice" role="status">Checking your beta account…</p>
<form hidden method="post"><label>Amuslate password<input id="password" type="password" required minlength="8" maxlength="256"></label>
<button type="button" id="show" aria-controls="password" aria-pressed="false">Show password</button>
<button id="submit">Sign in</button></form><button id="reset" hidden>Forgot password?</button>
<details><summary>Need help getting in?</summary>
<p>The email code verifies your address. Your Amuslate password is separate. Use the exact email on your invitation, including any + suffix.</p>
<p>On a shared device, check the verified email above. If it belongs to someone else, choose “Use another email” below. This signs you out of Cloudflare Access.</p>
<p>If a reset email does not arrive, check spam and ask the organizer to check the reset queue. Never share a password or code.</p></details>
<p><a href="/welcome">Check account again</a> · <a href="/cdn-cgi/access/logout">Use another email</a></p></main>
<script type="module" src="/entry.mjs"></script></html>`;

async function start(){
  const el=id=>document.getElementById(id);
  const form=document.querySelector('form');
  const notice=text=>el('notice').textContent=text;
  const entry=(action,extra={},token)=>fetch('/entry',{method:'POST',redirect:'error',
    headers:{'Content-Type':'application/json',...(token && {Authorization:'Bearer '+token})},
    body:JSON.stringify({action,...extra})});
  el('show').onclick=()=>{
    const field=el('password'), show=field.type==='password';
    field.type=show?'text':'password';
    el('show').textContent=show?'Hide password':'Show password';
    el('show').setAttribute('aria-pressed',String(show));
  };
  const info=await entry('status');
  if (info.status===403) return notice('Email verification passed, but this address has no active Amuslate invitation. Try the invited address or ask the organizer to check the tester list.');
  if(info.status===401) return notice('Email verification expired. Use another email below to restart verification with your invited address.');
  if (!info.ok) throw Error();
  const {state,email}=await info.json();
  const create=state==='create';
  el('address').textContent='Verified email · '+email;
  const config=await (await fetch('/assets/preview-services.json')).json();
  if (!config?.inviteOnly || config.origin!=='__BETA_ORIGIN__') throw Error();
  const {authRequest,browserSession}=await import('/assets/browser-session.mjs');
  let current;
  const store=browserSession(config,()=>current,()=>location.reload());
  if (!create) {
    current=await store.read().catch(()=>null);
    if (current?.accessToken && current.email?.toLowerCase()===email) {
      const restored=await store.fetch('/entry',{method:'POST',redirect:'error',
        headers:{'Content-Type':'application/json',Authorization:'Bearer '+current.accessToken},
        body:JSON.stringify({action:'verify'})});
      if (restored.status===204) return location.replace('/');
    }
  }
  el('title').textContent=create?'Create your Amuslate account':'Welcome back';
  notice(create?'Email verified. Choose a new Amuslate password of at least 8 characters. Save it for next time. The email code was for verification only.':'Enter your existing Amuslate password, not the email code. If you already created a password on another device, use it here.');
  el('password').autocomplete=create?'new-password':'current-password';
  el('submit').textContent=create?'Create account and continue':'Sign in';
  el('reset').hidden=create;
  el('reset').onclick=async()=>{
    el('reset').disabled=true;
    try{
      const res=await fetch(config.origin+'/functions/v1/beta-access',{method:'POST',
        headers:{apikey:config.key,'Content-Type':'application/json'},body:JSON.stringify({action:'request',email})});
      if(!res.ok) throw Error();
      notice('Reset requested. Check your inbox and spam. Open the link in this browser. If it never arrives, ask the organizer to check the reset queue.');
    } catch {notice('Could not request a reset. Please retry.');}
    finally {el('reset').disabled=false;}
  };
  let needsAccount=create;
  form.onsubmit=async event=>{
    event.preventDefault();
    if (el('submit').disabled) return;
    el('submit').disabled=true;
    const password=el('password').value;
    try {
      if (needsAccount) {
        notice('Creating your account…');
        const created=await entry('create',{password});
        if(created.status===409) return location.reload();
        if(created.status===422) return notice('Try a different password or reload to check if your account exists.');
        if(created.status!==201) throw Error();
        needsAccount=false;
        el('title').textContent='Account created';
        el('submit').textContent='Sign in';
        el('reset').hidden=false;
        el('password').autocomplete='current-password';
      }
      notice('Signing in…');
      const grant=await authRequest(config,'token?grant_type=password',{email,password});
      form.reset();
      if ((await entry('verify',{},grant.access_token)).status!==204) throw Error();
      current={accountId:grant.user.id,email,accessToken:grant.access_token,refreshToken:grant.refresh_token};
      if (!await store.save(current).catch(()=>false)) {
        await entry('logout').catch(()=>{});
        return notice('Your account exists. Allow site storage or open the beta link in a regular browser tab, then sign in with your password.');
      }
      location.replace('/matches#account');
    } catch(error) {
      notice(error.status===429?'Too many attempts. Wait a few minutes before trying again.':create&&!needsAccount?'Account created. Sign in with the password you just chose. You do not need a second account.':error.status===400?'Check your password and try again.':'Could not complete sign-in. Reload to check your account and try again.');
    } finally {el('submit').disabled=false;}
  };
  form.hidden=false;
}
