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
// Keep only a closed marker so an older tab cannot restore the discarded board.
async function discardSave(db,owner,slug,client,expected,base) {
  const key=[owner,slug];
  if(owner!=='guest'&&!client)throw Error('Reconnect before quitting.');
  const marker=await new Promise((resolve,reject)=>{
    const tx=db.transaction('games','readwrite');
    const store=tx.objectStore('games'),read=store.get(key);
    let next;
    read.onsuccess=()=>{
      const old=read.result;
      if((old?.revision??0)!==expected || (base!==undefined && (old?.base??0)>base))return;
      next={version:1,revision:expected+1,at:Date.now(),ended:true,state:{discarded:true},text:[],popups:[]};
      if(client) Object.assign(next,{base:base??old?.base??0,sent:old?.sent??null,pending:crypto.randomUUID()});
      store.put(next,key);
    };
    tx.oncomplete=()=>resolve(next);
    tx.onabort=()=>reject(Error('Could not clear this save.'));
  });
  if(!marker)throw Error('Save changed. Reload to review it.');
  if(client){
    const result=await cloudGame(db,client,owner,slug).push().catch(()=>'pending');
    if(result!=='saved')throw Error(result==='conflict'?'A newer cloud save exists. Reload to review it.':'Quit on device. Cloud update pending. Reconnect and refresh.');
  }
}

export async function attach(game){
  const label=document.getElementById('save-label'), badge=document.getElementById('turn-label');
  const setup=document.querySelector(setups);
  let db,key,revision=0,live=false,dirty=false,stale=false,restoring=false;
  let discarded=false;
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
      discarded=false;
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
    const exit=document.querySelector('[data-return-library]');
    if(exit){
      exit.textContent='Save and leave';
      const prompt=exit.closest('#modal-quit,#quitModal,#quit-modal')?.querySelector('p');
      if(prompt)prompt.textContent='Keep your progress for later, or quit to remove this game from Continue playing.';
      const quit=document.createElement('button');
      quit.type='button';
      quit.className=exit.className;
      quit.textContent='Quit without saving';
      quit.onclick=async event=>{
        event.stopPropagation();
        if(!confirm('Discard this game and remove it from Continue playing? This cannot be undone.'))return;
        if(stale||blocked){alert('Reload and review your saves first.');return}
        live=false;dirty=false;clearTimeout(timer);
        document.body.inert=true;
        try{
          if(revision) await discardSave(db,saves.owner,game.slug,saves.client,revision);
          stale=true;
          location.replace(document.querySelector('#save-bar a').href);
        }catch(error){alert(error.message);location.reload()}
      };
      exit.after(quit);
    }
    label.title=saves.owner==='guest'?'Guest save in this browser':'Saved for your account in this browser';
    if(data?.ended && data.state?.discarded){
      discarded=true;
      revision=data.revision;
      label.textContent='Autosave on';
    }else if(data){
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
    if(revision && !discarded && setup.contains(event.target) && /(?:start|initCheckers)\w*\(/.test(event.target.closest('button')?.getAttribute('onclick')||'') &&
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
    for(const row of rows) row.localRevision=row.data?.revision??0;
    let online=false;
    if(client){
      const index=await client.listBrowserSaves(owner).catch(()=>null);
      if(index?.status==='accepted'&&Array.isArray(index.data)){
        online=true;
        for(const row of rows){
          const entry=index.data.find(item=>item.game_id===row.slug);
          row.base=entry?.revision??0;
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
    for(const {link,data,conflict,slug,localRevision,base} of active){
      const a=document.createElement('a');
      a.href=link.href;
      a.textContent=link.textContent.trim()+(conflict?' · Review saves':'')+' ›';
      a.title='Saved '+new Date(data.at).toLocaleString();
      const line=document.createElement('div');
      line.className='save-choice';
      const name=link.textContent.trim();
      a.textContent=conflict?name+' · Review saves':'Continue '+name;
      line.append(a);
      if(!conflict){
        const quit=document.createElement('button');
        quit.type='button';quit.textContent='Quit game';
        quit.setAttribute('aria-label','Quit '+name+' without saving');
        quit.onclick=async()=>{
          if(!confirm('Discard '+name+' and remove it from Continue playing'+(client?' across your account':' on this device')+'? This cannot be undone.'))return;
          quit.disabled=true;
          try{await discardSave(db,owner,slug,client,localRevision,base)}
          catch(error){alert(error.message)}
          await refresh();
        };
        line.append(quit);
      }
      panel.append(line);
    }
  }
  await refresh();
  addEventListener('pageshow',e=>{if(e.persisted)void refresh()});
  document.addEventListener('visibilitychange',()=>{if(!document.hidden)void refresh()});
}
