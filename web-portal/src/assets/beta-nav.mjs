const link = document.getElementById('beta-link');
const form = document.getElementById('beta-feedback');
try {
  const config = await (await fetch('assets/preview-services.json',{cache:'no-store'})).json();
  if (config?.inviteOnly) {
    link.hidden = false;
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
