const link = document.getElementById('beta-link');
const form = document.getElementById('beta-feedback');
try {
  const config = await (await fetch('assets/preview-services.json',{cache:'no-store'})).json();
  if (config?.inviteOnly) {
    link.hidden = false;
    document.getElementById('account-link').hidden = false;
    if (!form && !document.getElementById('beta-invite-form')) {
      void restoreHeader(config).catch(() => {});
    }
    const exit = document.getElementById('beta-signout');
    exit?.addEventListener('click', async event => {
      event.preventDefault();
      if (!confirm('Sign out of Amuslate and Cloudflare Access? This also ends other Access sessions for this organization.')) return;
      if (form) {
        const { endBetaSession } = await import('./matches.mjs');
        if (!await endBetaSession()) return;
      } else {
        const {browserSession,authRequest}=await import('./browser-session.mjs');
        const store=browserSession(config,()=>null,()=>{});
        const grant=await store.read().catch(()=>null);
        if (grant) {
          await store.clear(grant);
          await authRequest(config,'logout?scope=local',{},grant.accessToken).catch(()=>{});
        }
      }
      if ('BroadcastChannel' in window) {
        const channel = new BroadcastChannel('amuslate-beta-exit');
        channel.postMessage('sign-out');
        channel.close();
      }
      location.replace('/cdn-cgi/access/logout');
    });
    document.addEventListener('click',event=>{
        if (!event.target.closest('#library')) return;
        const path = event.target.closest('a')?.getAttribute('href') ?? '';
        const slug = /^assets\/games\/(?:[\w-]+\/)*([\w-]+)\.html$/.exec(path)?.[1];
        if (slug && !event.ctrlKey && !event.metaKey && !event.shiftKey) {
          try { sessionStorage.setItem('amuslate-local-return',slug); } catch {}
        }
    });
    if (document.getElementById('library')) {
      try { sessionStorage.setItem('amuslate-browsed','yes'); } catch {}
    }
    if (form) link.onclick = event => {
      event.preventDefault();
      location.hash = 'beta-feedback';
      if (document.getElementById('member').hidden) {
        document.getElementById('credentials').elements.email.focus();
      } else {
        form.open = true;
        form.scrollIntoView();
        form.querySelector('select').focus();
      }
    };
  }
} catch { /* Local play stays available without account services. */ }

async function restoreHeader(config) {
  const [{ browserSession }, { AmuslateOnlineClient }] = await Promise.all([
    import('./browser-session.mjs'), import('./online-client.mjs'),
  ]);
  const count = document.getElementById('match-count');
  const admin = document.querySelector('.admin-nav');
  let grant, active = true, pending = false;
  function reset() {
    active = false;
    grant = null;
    count.hidden = admin.hidden = true;
    count.textContent = '';
    document.getElementById('account-link').classList.remove('signed-in');
  }
  const shared = browserSession(config, () => grant, () => {
    reset();
    location.reload();
  });
  grant = await shared.read();
  if (!grant || !active) return;
  const client = new AmuslateOnlineClient({projectOrigin:config.origin, publishableKey:config.key,
    getSession:() => grant, fetch:shared.fetch});
  async function update() {
    if (!active || pending || document.hidden) return;
    pending = true;
    try {
      const result = await client.betaLobby();
      if (!active) return;
      if (result.status === 'sign-in') {
        const expired = grant;
        reset();
        await shared.clear(expired);
        return;
      }
      if (result.status !== 'accepted' || !Array.isArray(result.data?.updates)) return;
      document.getElementById('account-link').classList.add('signed-in');
      const hero=document.querySelector('.hero-copy');
      try{
        const last=localStorage.getItem('amuslate-tables/'+grant.accountId+'/open');
        if(!last)hero?.querySelector('.resume-online')?.remove();
        if(hero && last && !hero.querySelector('.resume-online')){
          const resume=document.createElement('a');
          resume.href='matches.html#continue';
          resume.className='button resume-online';
          resume.textContent='Continue online match';
          hero.querySelector('p').after(resume);
        }
      }catch{}
      const size = result.data.updates.length;
      count.hidden = !size;
      count.textContent = size ? String(size) : '';
      count.title = size + ' match updates';
    } finally { pending = false; }
  }
  document.addEventListener('visibilitychange', update);
  setInterval(update,20000);
  await update();
  if (active) {
    const controls = await client.catalogControls();
    if (active && controls.status === 'accepted' && Array.isArray(controls.data)) {
      admin.href = 'matches.html#beta-admin';
      admin.hidden = false;
    }
  }
}
