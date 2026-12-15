import {browserSession} from './browser-session.mjs';

async function openSaves() {
  const config=await (await fetch(new URL('./preview-services.json',import.meta.url),{cache:'no-store',signal:AbortSignal.timeout(6000)})).json();
  let grant;
  if(config?.inviteOnly){
    const session=browserSession(config,()=>grant,()=>location.reload());
    grant=await Promise.race([session.read(),new Promise((_,reject)=>setTimeout(()=>reject(Error('Session unavailable')),6000))]);
  }
  const owner=grant?.accountId || 'guest';
  const db=await new Promise((resolve,reject)=>{
    const request=indexedDB.open('amuslate-local-games',1);
    request.onupgradeneeded=()=>request.result.createObjectStore('games');
    request.onsuccess=()=>resolve(request.result);
    request.onerror=()=>reject(request.error);
    setTimeout(()=>reject(Error('Storage unavailable')),6000);
    request.onblocked=()=>reject(Error('Storage blocked'));
  });
  return {db,owner};
}

function load(db,key){
  return new Promise((resolve,reject)=>{
    const request=db.transaction('games').objectStore('games').get(key);
    request.onsuccess=()=>resolve(request.result);
    request.onerror=()=>reject(request.error);
  });
}

const setups='#setupModal,#modal-setup,#setup-modal';
const overlays='#privacy-shield,#modal-wild,#modal-color,#endModal,#modal-gameover,#gameover-modal';
const open=node=>node.classList.contains('open')||node.classList.contains('active');
const labels='#bj-banner,#mode-badge,#matchMeta,#top-mode-badge,#c4Target,#hud-mode,#shield-msg,#endModal [id],#modal-gameover [id],#gameover-modal [id]';
export async function attach(game){
  const label=document.getElementById('save-label'), badge=document.getElementById('turn-label');
  const setup=document.querySelector(setups);
  let db,key,revision=0,live=false,dirty=false,stale=false,restoring=false;
  function warn(message){
    label.textContent=message;
    label.className='save-warning';
  }
  function conflict(){
    stale=true;
    warn('Newer save · Reload');
    label.onclick=()=>location.reload();
  }
  function update(){
    const ended=[...document.querySelectorAll('#endModal,#modal-gameover,#gameover-modal')].some(open);
    badge.textContent=ended?'Game over':game.turn();
    badge.hidden=!badge.textContent;
    return ended;
  }
  function save(){
    dirty=false;
    if(!live || open(setup) || restoring || stale)return;
    const ended=update();
    if(!db)return;
    try{
      const state=structuredClone(game.read());
      const popups=[...document.querySelectorAll(overlays)].filter(open).map(n=>[n.id,n.classList.contains('open')?'open':'active']);
      const text=[...document.querySelectorAll(labels)].filter(n=>!n.children.length && !n.matches('button,input,select')).map(n=>[n.id,n.textContent]);
      const expected=revision++;
      const data={version:1,revision,at:Date.now(),state,popups,text,ended};
      const tx=db.transaction('games','readwrite');
      const store=tx.objectStore('games');
      const previous=store.get(key);
      label.textContent='Saving…';
      previous.onsuccess=()=>{
        if((previous.result?.revision??0)!==expected){conflict();return}
        store.put(data,key);
      };
      tx.oncomplete=()=>{
        if(!stale && revision===data.revision){label.className='';label.textContent='Saved on device'}
      };
      tx.onabort=()=>{stale=true;warn('Save failed')};
    }catch{warn('Not saved')}
  }
  function changed(){
    if(!live||dirty||restoring||stale)return;
    dirty=true;
    queueMicrotask(save);
  }
  try{
    const saves=await openSaves();
    db=saves.db;
    key=[saves.owner,game.slug];
    const data=await load(db,key);
    label.title=saves.owner==='guest'?'Guest save in this browser':'Saved for your account in this browser';
    if(data){
      revision=data.revision;
      if(data.version!==1)throw Error();
      restoring=true;
      setup.classList.remove('active','open');
      game.restore(data.state,data.ended);
      if(game.slug==='texas_holdem_v1')document.getElementById('next-hand').hidden=data.state.players.filter(p=>p.stack>0).length<2;
      for(const [id,value] of data.text){
        const target=document.getElementById(id);
        if(target?.matches(labels)&&!target.children.length)target.textContent=value;
      }
      for(const [id,cls] of data.popups){
        const target=document.getElementById(id);
        if(target?.matches(overlays))target.classList.add(cls);
      }
      restoring=false;
      update();
      label.textContent='Resumed · Saved';
    }else label.textContent='Autosave on';
    addEventListener('pageshow',async e=>{
      if(e.persisted && (await load(db,key))?.revision>revision)location.reload();
    });
  }catch{
    db=null;
    warn('Not saved');
    if(restoring){setup.classList.add(setup.id==='setupModal'?'open':'active');restoring=false}
  }finally{
    live=true;
    game.watch(changed);
    document.body.inert=false;
    dispatchEvent(new Event('resize'));
  }
  document.addEventListener('click',event=>{
    if(revision && setup.contains(event.target) && /(?:start|initCheckers)\w*\(/.test(event.target.closest('button')?.getAttribute('onclick')||'') &&
        !confirm('Start a new game and replace your saved game on this device?')){
      event.preventDefault();event.stopImmediatePropagation();
    }
  },true);
  document.addEventListener('click',e=>{
    if(!e.target.closest?.('#save-bar,#game-zoom,[data-return-library]'))changed();
  });
  document.addEventListener('keydown',e=>{if(e.key.length===1||e.key==='Backspace'||e.key==='Enter')changed()});
  document.addEventListener('visibilitychange',()=>{if(document.hidden&&(dirty||game.slug==='sudoku'))save()});
  addEventListener('pagehide',()=>{if(dirty||game.slug==='sudoku')save()});
}

export async function showSaves(launcher){
  const {db,owner}=await openSaves();
  const panel=document.createElement('section');
  panel.className='continue-games';
  launcher.before(panel);
  const links=[...launcher.querySelectorAll('a[href*="games/"]')];
  async function refresh(){
    const rows=await Promise.all(links.map(async link=>{
      const slug=link.getAttribute('href').split('/').pop().replace('.html','');
      return {link,data:await load(db,[owner,slug])};
    }));
    panel.replaceChildren();
    const active=rows.filter(r=>r.data?.version===1&&!r.data.ended).sort((a,b)=>b.data.at-a.data.at);
    panel.hidden=!active.length;
    if(!active.length)return;
    const title=document.createElement('h2');
    title.textContent='Continue on this device';
    panel.append(title);
    for(const {link,data} of active){
      const a=document.createElement('a');
      a.href=link.href;
      a.textContent=link.textContent.trim()+' ›';
      a.title='Saved '+new Date(data.at).toLocaleString();
      panel.append(a);
    }
  }
  await refresh();
  addEventListener('pageshow',e=>{if(e.persisted)void refresh()});
  document.addEventListener('visibilitychange',()=>{if(!document.hidden)void refresh()});
}
