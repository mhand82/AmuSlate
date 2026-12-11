const form = document.getElementById('beta-invite-form');
const status = document.getElementById('beta-invite-status');
let tokenHash = new URLSearchParams(location.hash.slice(1)).get('invite');
// The invite is a bearer credential. Keep it out of navigation history and storage.
if (location.hash) history.replaceState(null, '', location.pathname + location.search);

async function start() {
  const response = await fetch('assets/preview-services.json', { cache: 'no-store' });
  const config = await response.json();
  if (!config?.inviteOnly || new URL(config.origin).origin !== config.origin ||
      !config.origin.startsWith('https://') || !/^sb_publishable_[A-Za-z0-9_-]+$/.test(config.key)) {
    status.textContent = 'Beta invitations are unavailable on this build.';
    return;
  }
  if (!/^[A-Za-z0-9_-]{32,128}$/.test(tokenHash ?? '')) {
    status.textContent = 'Open the private invitation link you received.';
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
  form.onsubmit = async event => {
    event.preventDefault();
    if (form.inert) return;
    const password = form.elements.password.value;
    form.inert = true;
    status.textContent = 'Setting up your account…';
    try {
      if (!grant) {
        const verification = await auth('verify', 'POST', { type: 'invite', token_hash: tokenHash });
        if ([400, 401, 403, 422].includes(verification.status)) {
          tokenHash = null;
          form.reset();
          form.hidden = true;
          status.textContent = 'This invitation has expired or was used. Try signing in, or ask for a fresh link.';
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
      status.textContent = 'Your beta account is ready. Sign in with ' + email + '.';
      await auth('logout?scope=local', 'POST', {}, accessToken).catch(() => {});
    } catch {
      status.textContent = 'Setup could not be confirmed. Try again with the same password.';
    } finally {
      form.inert = false;
      if (!form.hidden) form.elements.password.focus();
    }
  };
}

start().catch(() => { status.textContent = 'The beta account service is unavailable.'; });
