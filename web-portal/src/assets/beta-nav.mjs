const link = document.getElementById('beta-link');
const form = document.getElementById('beta-feedback');
try {
  const config = await (await fetch('assets/preview-services.json',{cache:'no-store'})).json();
  if (config?.inviteOnly) {
    link.hidden = false;
    if (document.getElementById('library')) {
      document.getElementById('library').addEventListener('click',event=>{
        const path = event.target.closest('a')?.getAttribute('href') ?? '';
        const slug = /^assets\/games\/(?:[\w-]+\/)*([\w-]+)\.html$/.exec(path)?.[1];
        if (slug && !event.ctrlKey && !event.metaKey && !event.shiftKey) {
          try { sessionStorage.setItem('amuslate-local-return',slug); } catch {}
        }
      });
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
