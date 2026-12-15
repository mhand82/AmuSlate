import {browserSession} from './browser-session.mjs';

import {AmuslateOnlineClient} from './online-client.mjs';
import {cloudGame} from './cloud-game.mjs';

async function openSaves() {
  const config=await (await fetch(new URL('./preview-services.json',import.meta.url),{cache:'no-store',signal:AbortSignal.timeout(6000)})).json();
  let grant,client;
  if(config?.inviteOnly){
    const session=browserSession(config,()=>grant,()=>location.reload());
    grant=await Promise.race([session.read(),new Promise((_,reject)=>setTimeout(()=>reject(Error('Session unavailable')),6000))]);
    if(grant?.accountId && navigator.locks && typeof CompressionStream==='function' && typeof DecompressionStream==='function'){
      client=new AmuslateOnlineClient({projectOrigin:config.origin,publishableKey:config.key,
        getSession:()=>grant,fetch:session.fetch});
    }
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
  return {db,owner,client};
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
  let cloud,blocked=false,syncing=false,timer,backoff=5000;
  function blockedSync(){
    blocked=true;
    warn('Two saves · Review');
    label.onclick=()=>location.reload();
    label.tabIndex=0;
    label.onkeydown=e=>{if(e.key==='Enter'||e.key===' ')location.reload()};
  }
  function queue(delay=180){
    if(!cloud||blocked||stale||!db)return;
    clearTimeout(timer);
    timer=setTimeout(sync,delay);
  }
  async function sync(){
    if(syncing||blocked||stale||!db)return;
    syncing=true;
    const start=revision;
    const result=await cloud.push().catch(()=>'pending');
    syncing=false;
    if(stale || !db)return;
    if(result==='conflict'){blockedSync();return}
    if(start!==revision||result==='again'){queue();return}
    if(result==='saved'){
      label.className='';
      label.textContent='Cloud saved';
      label.onclick=null;timer=null;
      backoff=5000;
    }else{
      warn('Device only · Retry');
      label.onclick=()=>queue(0);
      queue(backoff);
      backoff=Math.min(120000,backoff*2);
    }
  }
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
        if(cloud){
          data.base=previous.result?.base??0;
          data.sent=previous.result?.sent??null;
          data.pending=crypto.randomUUID();
        }
        store.put(data,key);
      };
      tx.oncomplete=()=>{
        if(!stale && revision===data.revision){
          if(blocked){blockedSync();return}
          label.className='';
          label.textContent=cloud?'Device saved · Syncing':'Saved on device';
          queue();
        }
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
    let data=await load(db,key);
    let offline=false;
    if(saves.client){
      cloud=cloudGame(db,saves.client,saves.owner,game.slug);
      label.textContent='Checking cloud…';
      try{
        const check=await cloud.pull();
        data=check.local;
        blocked=!!check.conflict;
      }catch{offline=true}
    }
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
    if(cloud){
      if(blocked)blockedSync();
      else if(data && (data.pending||data.base===undefined)){
        label.textContent='Device saved · Syncing';
        queue(0);
      }else if(offline)warn('Device only');
      else label.textContent=data?'Resumed · Cloud':'Cloud save on';
      addEventListener('online',async()=>{
        const current=await load(db,key);
        if(current?.pending||current&&current.base===undefined)queue(0);
        else if(!current&&offline){label.textContent='Reconnect · Reload';label.onclick=()=>location.reload()}
      });
      document.addEventListener('visibilitychange',()=>{if(document.hidden&&revision&&!blocked&&!syncing&&timer)queue(0)});
    }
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
        !confirm('Start a new game and replace your saved game'+(cloud?' on this account?':' on this device?'))){
      event.preventDefault();event.stopImmediatePropagation();
    }
  },true);
  document.addEventListener('click',e=>{
    if(!e.target.closest?.('#save-bar,#game-zoom,[data-return-library]'))changed();
  });
  document.addEventListener('keydown',e=>{if(!e.target.closest?.('#save-bar') && (e.key.length===1||e.key==='Backspace'||e.key==='Enter'))changed()});
  document.addEventListener('visibilitychange',()=>{if(document.hidden&&(dirty||game.slug==='sudoku'))save()});
  addEventListener('pagehide',()=>{if(dirty||game.slug==='sudoku')save()});
}

export async function showSaves(launcher){
  const {db,owner,client}=await openSaves();
  const panel=document.createElement('section');
  panel.className='continue-games';
  launcher.before(panel);
  const links=[...launcher.querySelectorAll('a[href*="games/"]')];
  async function refresh(){
    const rows=await Promise.all(links.map(async link=>{
      const slug=link.getAttribute('href').split('/').pop().replace('.html','');
      return {link,slug,data:await load(db,[owner,slug])};
    }));
    let online=false;
    if(client){
      const index=await client.listBrowserSaves(owner).catch(()=>null);
      if(index?.status==='accepted'&&Array.isArray(index.data)){
        online=true;
        for(const row of rows){
          const entry=index.data.find(item=>item.game_id===row.slug);
          if(row.data && (row.data.pending||row.data.base===undefined)){
            if(!entry||entry.revision===(row.data.base??0))
              void cloudGame(db,client,owner,row.slug).push().catch(()=>{});
            row.conflict=!!entry && entry.revision!==(row.data.base??0);
          }else if(entry){
            row.data={version:1,at:Date.parse(entry.updated_at),ended:entry.ended};
          }
        }
      }
    }
    panel.replaceChildren();
    const active=rows.filter(r=>r.conflict||(r.data?.version===1&&!r.data.ended)).sort((a,b)=>b.data.at-a.data.at);
    panel.hidden=!active.length;
    if(!active.length)return;
    const title=document.createElement('h2');
    title.textContent=online?'Continue playing':'Continue on this device';
    panel.append(title);
    for(const {link,data,conflict} of active){
      const a=document.createElement('a');
      a.href=link.href;
      a.textContent=link.textContent.trim()+(conflict?' · Review saves':'')+' ›';
      a.title='Saved '+new Date(data.at).toLocaleString();
      panel.append(a);
    }
  }
  await refresh();
  addEventListener('pageshow',e=>{if(e.persisted)void refresh()});
  document.addEventListener('visibilitychange',()=>{if(!document.hidden)void refresh()});
}
