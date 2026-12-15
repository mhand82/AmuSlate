const form = document.getElementById('beta-invite-form');
const status = document.getElementById('beta-invite-status');
const recovery = location.hash.startsWith('#reset=');
let tokenHash = new URLSearchParams(location.hash.slice(1)).get(recovery?'reset':'invite');
const activation = !recovery && tokenHash?.startsWith('v2_');
if(recovery) {
  document.title='Reset password | Amuslate';
  document.getElementById('invite-heading').textContent='Reset your Amuslate password';
  form.querySelector('p').textContent='Choose a new password for your existing beta account.';
  form.querySelector('button').textContent='Reset password';
}
// The invite is a bearer credential. Keep it out of navigation history and storage.
if (location.hash) history.replaceState(null, '', location.pathname + location.search);

async function start() {
  const response = await fetch('assets/preview-services.json', { cache: 'no-store',signal:AbortSignal.timeout(10000) });
  const config = await response.json();
  if (!config?.inviteOnly || new URL(config.origin).origin !== config.origin ||
      !config.origin.startsWith('https://') || !/^sb_publishable_[A-Za-z0-9_-]+$/.test(config.key)) {
    status.textContent = 'Beta invitations are unavailable on this build.';
    return;
  }
  if (!/^[A-Za-z0-9_-]{32,128}$/.test(tokenHash ?? '')) {
    status.textContent = 'The private link is missing or incomplete. After entering your Cloudflare PIN, reopen the full link from your email in this same browser. You should see a password field here.';
    return;
  }

  let grant;
  async function auth(path, method, data, token) {
    const headers = { 'Content-Type': 'application/json', apikey: config.key };
    if (token) headers.Authorization = 'Bearer ' + token;
    return fetch(config.origin + '/auth/v1/' + path, {
      method, headers, body: JSON.stringify(data), credentials: 'omit',
      redirect: 'error', cache: 'no-store', signal: AbortSignal.timeout(8000),
    });
  }

  status.textContent = 'Choose a password for your beta account.';
  form.hidden = false;
  form.elements.password.focus();
  form.onsubmit = async event => {
    event.preventDefault();
    if (form.inert) return;
    const password = form.elements.password.value;
    form.inert = true;
    status.textContent = recovery?'Changing your password…':'Setting up your account…';
    try {
      if(activation) {
        const result=await fetch(config.origin+'/functions/v1/beta-access',{
          method:'POST',credentials:'omit',redirect:'error',cache:'no-store',signal:AbortSignal.timeout(20000),
          headers:{apikey:config.key,'Content-Type':'application/json'},
          body:JSON.stringify({action:'activate',token:tokenHash,password})
        });
        if(result.status===400) {
          status.textContent='Use a password between 8 and 256 characters and check the invitation link.';
          return;
        }
        if(![201,409,410].includes(result.status)) throw Error();
        tokenHash=null;
        form.reset();
        form.hidden=true;
        status.textContent=result.status===201?'Your beta account is ready. Sign in with your invited email.':
          'This link has expired, was replaced or could not be activated. Try signing in if you already set a password, or ask for a fresh invitation.';
        return;
      }
      if (!grant) {
        const verification = await auth('verify', 'POST', { type: recovery?'recovery':'invite', token_hash: tokenHash });
        if ([400, 401, 403, 422].includes(verification.status)) {
          tokenHash = null;
          form.reset();
          form.hidden = true;
          status.textContent = recovery?'This reset link is invalid, expired or already used. Choose Forgot password? on the sign-in page to request another.':'This invitation has expired or was used. Try signing in, or ask for a fresh link.';
          return;
        }
        if (!verification.ok) throw new Error('verification unavailable');
        grant = await verification.json();
        if (!grant.access_token || !grant.user?.email) {
          grant = null;
          throw new Error('verification incomplete');
        }
        tokenHash = null;
      }
      const update = await auth('user', 'PUT', { password }, grant.access_token);
      if ([401, 403].includes(update.status)) {
        grant = null;
        form.reset();
        form.hidden = true;
        status.textContent = 'This setup session has expired. Try signing in, or ask for a fresh link.';
        return;
      }
      if ([400, 422].includes(update.status)) {
        status.textContent = 'The account service declined that password. Try a different password, or try signing in if setup was interrupted.';
        return;
      }
      if (!update.ok) throw new Error('password update unavailable');

      const { access_token: accessToken, user: { email } } = grant;
      grant = null;
      form.reset();
      form.hidden = true;
      status.textContent = recovery?'Password changed. Sign in with your new password.':'Your beta account is ready. Sign in with ' + email + '.';
      await auth(recovery?'logout?scope=global':'logout?scope=local', 'POST', {}, accessToken).catch(() => {});
    } catch {
      status.textContent = 'Could not confirm the change. Try signing in with the new password or ask for a fresh link.';
    } finally {
      form.inert = false;
      if (!form.hidden) form.elements.password.focus();
    }
  };
}

async function showSetup(){
  try {await start()}
  catch {
    status.textContent='Could not load the password form. Check your connection and try again. ';
    const retry=document.createElement('button');
    retry.type='button';
    retry.textContent='Try again';
    retry.onclick=()=>{status.textContent='Loading…';void showSetup()};
    status.append(retry);
  }
}
void showSetup();
