// Only the beta account service can mint a usable dispatch ticket.
// No addresses, links or tokens are logged or returned to the caller.
const service='https://eiqhoyihkovotqythwmp.supabase.co/functions/v1/beta-access';
const site='https://amuslate-beta.amuslate-preview.pages.dev';
const sender='accounts@beta.amuslate.com';
export default {
  async fetch(request,env) {
    const finish=status=>new Response(null,{status,headers:{'Cache-Control':'no-store'}});
    if (request.method!=='POST'||new URL(request.url).pathname!=='/dispatch') return finish(404);
    if (request.headers.get('content-type')!=='text/plain' ||
        Number(request.headers.get('content-length'))>64) return finish(400);
    let stage=400;
    try {
      const ticket=await request.text();
      if (!/^[a-f0-9]{64}$/.test(ticket)) return finish(400);
      stage=504;
      const grant=await fetch(service,{
        method:'POST',redirect:'manual',
        headers:{'Content-Type':'application/json','X-Mailer-Key':env.MAILER_KEY},
        body:JSON.stringify({action:'dispatch',ticket})
      });
      if (!grant.ok) return finish(grant.status===403?403:503);
      stage=502;
      const {address,token}=await grant.json();
      if(typeof address!=='string'||!/^([^\s@,;<>]+)@([^\s@,;<>]+)$/.test(address)||
          typeof token!=='string'||!/^[A-Za-z0-9_-]{32,128}$/.test(token)) return finish(502);
      const link=site+'/beta-invite.html#reset='+token;
      await env.EMAIL.send({
        from:{email:sender,name:'Amuslate'},to:address,
        subject:'Reset your Amuslate beta password',
        text:'Someone requested a new password for your Amuslate beta account.\n\nOpen the private beta first and enter your Cloudflare email PIN if asked: '+site+'/\n\nThen open this one-time link in the same browser to choose a new password:\n'+link+'\n\nUse the link promptly and keep it private. If you did not request this, ignore this email. Your password has not changed.',
        html:'<div style="max-width:520px;margin:auto;font:16px/1.6 Arial,sans-serif;color:#191919"><strong>AMUSLATE</strong><h1 style="font-size:24px">Reset your beta password</h1><p>Someone requested a new password for your Amuslate beta account.</p><p>First, <a href="'+site+'/">open the private beta</a> and enter your Cloudflare email PIN if asked. Then open the link below in the same browser.</p><p><a style="display:inline-block;background:#191919;color:white;padding:12px 20px;text-decoration:none;border-radius:6px" href="'+link+'">Choose a new password</a></p><p>This link is single-use. Use it promptly and keep it private.</p><p>If you didn’t request this, ignore this email. Your password hasn’t changed.</p></div>'
      });
      return finish(204);
    } catch { return finish(stage); }
  }
};
