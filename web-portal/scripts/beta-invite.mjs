// Runs only in a trusted environment against the isolated beta Auth service.
import {randomBytes,createHash} from 'node:crypto';
const [email] = process.argv.slice(2);
const mode = process.env.AMUSLATE_BETA_LINK_MODE || 'tester';
const origin = process.env.AMUSLATE_BETA_AUTH_ORIGIN;
const site = process.env.AMUSLATE_BETA_SITE_ORIGIN;
const key = process.env.AMUSLATE_BETA_ADMIN_KEY;
const publishable = process.env.AMUSLATE_BETA_PUBLISHABLE_KEY;

async function generateInvite() {
  if (!email || !/^[^\s@]+@[^\s@]+\.[^\s@]+$/.test(email) || process.argv.length !== 3 ||
      !key || !/^sb_publishable_[A-Za-z0-9_-]+$/.test(publishable ?? '') ||
      [origin, site].some(value => !value?.startsWith('https://') || new URL(value).origin !== value)) {
    throw new Error('Set the isolated beta site and Auth origins, publishable and admin keys, then supply one tester email.');
  }
  // Require an explicit setting from Auth before creating any tester accounts.
  const headers = { 'Content-Type': 'application/json', apikey: publishable };
  const signup = await fetch(origin + '/auth/v1/settings', {
    headers, redirect: 'error', signal: AbortSignal.timeout(8000),
  });
  if (!signup.ok || (await signup.json()).disable_signup !== true) {
    throw new Error('The beta Auth service has not confirmed that public signup is disabled.');
  }
  if (!['tester','owner','reset'].includes(mode)) throw Error('Unknown link type.');
  if (mode==='tester') {
    const token='v2_'+randomBytes(32).toString('hex');
    const p_digest=createHash('sha256').update(token).digest('hex');
    const issued=await fetch(origin+'/rest/v1/rpc/issue_beta_activation',{
      method:'POST',redirect:'error',signal:AbortSignal.timeout(8000),
      headers:{'Content-Type':'application/json',apikey:key,Authorization:'Bearer '+key},
      body:JSON.stringify({p_email:email,p_digest}),
    });
    if(!issued.ok || !Number.isFinite(Date.parse(await issued.json())))
      throw Error('Cannot issue a new invitation. Check the reservation or use password recovery for an existing account.');
    console.log(site+'/beta-invite.html#invite='+token);
    return;
  }
  const recovery=mode==='reset';
  const response = await fetch(origin + '/auth/v1/admin/generate_link', {
    method: 'POST', redirect: 'error', signal: AbortSignal.timeout(8000),
    headers: { 'Content-Type': 'application/json', apikey: key, Authorization: 'Bearer ' + key },
    body: JSON.stringify({ type: recovery?'recovery':'invite', email }),
  });
  if (!response.ok) throw new Error('The invitation was not generated. Account service HTTP ' + response.status + '.');
  const { hashed_token: token } = await response.json();
  if (!/^[A-Za-z0-9_-]{32,128}$/.test(token ?? '')) throw new Error('The account service did not return a valid invitation.');
  // Printed only on the requester's terminal. This URL provides account access.
  console.log(site + '/beta-invite.html#'+(recovery?'reset':'invite')+'=' + token);
}

generateInvite().catch(error => {
  console.error(error instanceof TypeError ? 'Could not reach the beta account service.' : error.message);
  process.exitCode = 1;
});
