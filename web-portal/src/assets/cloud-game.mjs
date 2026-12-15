// Preserve shared references (selected cards, undo stacks) and Sudoku pencil marks.
const maxBytes=4*1024*1024;
export async function encodeGame(game,snapshot){
  const nodes=[], seen=new Map();
  function ref(value){
    if(value===undefined)return {u:1};
    if(value===null||typeof value!=='object')return value;
    if(seen.has(value))return {r:seen.get(value)};
    const r=nodes.length;
    seen.set(value,r);
    nodes.push(null);
    nodes[r]=value instanceof Set?['set',Array.from(value,ref)]:
      Array.isArray(value)?['array',value.map(ref)]:
      ['object',Object.entries(value).map(([key,v])=>[key,ref(v)])];
    return {r};
  }
  const {state,text,popups,ended}=snapshot;
  ref({game,state,text,popups,ended});
  const raw=new TextEncoder().encode(JSON.stringify(nodes));
  if(raw.length>maxBytes)throw Error('Large game');
  const stream=new Blob([raw]).stream().pipeThrough(new CompressionStream('gzip'));
  const bytes=new Uint8Array(await new Response(stream).arrayBuffer());
  let binary='';
  for(let i=0;i<bytes.length;i+=8192)binary+=String.fromCharCode(...bytes.subarray(i,i+8192));
  return {format:'browser-v1',ended,body:btoa(binary)};
}

export async function decodeGame(game,packet){
  if(packet?.format!=='browser-v1'||typeof packet.body!=='string'||packet.body.length>262144)throw Error('Unsupported save');
  const bytes=Uint8Array.from(atob(packet.body),c=>c.charCodeAt(0));
  const reader=new Blob([bytes]).stream().pipeThrough(new DecompressionStream('gzip')).getReader();
  const chunks=[];
  let size=0;
  while(true){
    const {done,value}=await reader.read();
    if(done)break;
    size+=value.length;
    if(size>maxBytes){await reader.cancel();throw Error('Large game')}
    chunks.push(value);
  }
  const nodes=JSON.parse(await new Blob(chunks).text());
  const values=nodes.map(([type])=>type==='set'?new Set():type==='array'?[]:{});
  function read(v){
    if(!v||typeof v!=='object')return v;
    if(v.u===1)return undefined;
    if(!Number.isInteger(v.r)||!values[v.r])throw Error('Invalid reference');
    return values[v.r];
  }
  nodes.forEach(([type,items],i)=>{
    const target=values[i];
    for(const item of items){
      if(type==='set')target.add(read(item));
      else if(type==='array')target.push(read(item));
      else{
        const [k,v]=item;
        if(typeof k!=='string'||['__proto__','constructor','prototype'].includes(k))throw Error('Invalid key');
        target[k]=read(v);
      }
    }
  });
  const result=values[0];
  if(result?.game!==game||!result.state||!Array.isArray(result.popups)||!Array.isArray(result.text)||result.ended!==packet.ended)throw Error('Wrong save');
  return result;
}

// Commit sync metadata on the latest device copy, even if another move was
// made during the network request. Never replace a newer board in this tab.
function change(db,key,edit){
  return new Promise((resolve,reject)=>{
    const tx=db.transaction('games','readwrite');
    const store=tx.objectStore('games'),req=store.get(key);
    let data;
    req.onsuccess=()=>{
      data=req.result;
      const next=edit(data);
      if(next){data=next;store.put(data,key)}
    };
    tx.oncomplete=()=>resolve(data);
    tx.onabort=()=>reject(Error('Device write failed'));
  });
}

function choose(local,remote){
  return new Promise(resolve=>{
    const dialog=document.createElement('dialog');
    dialog.style.cssText='max-width:min(92vw,390px);padding:20px;border:2px solid;border-radius:12px;font:16px/1.4 system-ui';
    const title=document.createElement('h2');
    title.textContent='Which game do you want to keep?';
    const info=document.createElement('p');
    info.textContent='Both copies changed. Choosing one will replace the other. Wait to decide and both will stay separate.';
    dialog.append(title,info);
    for(const [value,text,time] of [['cloud','Keep cloud game',remote.updated_at],['local','Keep device game',local.at],['later','Decide later']]){
      const b=document.createElement('button');
      b.textContent=text+(time?' · '+new Date(time).toLocaleString():'');
      b.style.cssText='width:100%;padding:10px;margin-top:8px;font:600 14px system-ui;border:1px solid;border-radius:6px';
      b.onclick=()=>dialog.close(value);
      dialog.append(b);
    }
    const inert=document.body.inert;
    document.body.inert=false;
    dialog.onclose=()=>{document.body.inert=inert;dialog.remove();resolve(dialog.returnValue||'later')};
    document.body.append(dialog);
    dialog.showModal();
  });
}

export function cloudGame(db,client,owner,gameId){
  const key=[owner,gameId],scope={accountId:owner,gameId};
  const lock=fn=>navigator.locks.request('amuslate-save/'+owner+'/'+gameId,fn);
  const get=async()=>{
    const result=await client.getMyCloudCheckpoint(scope);
    if(result.status!=='accepted')throw Error('Sync unavailable');
    return result.data;
  };
  async function pull(){
    const remote=await get();
    let local=await change(db,key,current=>{
      // A previous request was committed but the page closed before its receipt.
      if(remote.revision && current?.sent===remote.action_id)
        return {...current,base:remote.revision,sent:null,
          pending:current.pending===remote.action_id?null:current.pending};
    });
    if(!remote.revision || remote.revision===(local?.base??0))return {local};
    if((local?.base??0)>remote.revision)throw Error('Older cloud revision');
    const model=await decodeGame(gameId,remote.state);
    const action=local && (local.pending||local.base===undefined)?await choose(local,remote):'cloud';
    if(action==='later')return {local,conflict:true};
    const data=await change(db,key,current=>{
      if(current?.revision!==local?.revision)return;
      if(action==='local')return {...current,base:remote.revision,sent:null,pending:crypto.randomUUID()};
      return {...model,version:1,revision:(current?.revision??0)+1,at:Date.parse(remote.updated_at),
        base:remote.revision,sent:null,pending:null};
    });
    return {local:data,conflict:data?.base!==remote.revision};
  }
  async function push(){
    const before=await change(db,key,()=>null);
    if(before?.sent && before.sent!==before.pending){
      const remote=await get();
      if(remote.action_id===before.sent){
        await change(db,key,local=>local?.sent===before.sent?{...local,base:remote.revision,sent:null}:null);
      }else if(remote.revision!==(before.base??0))return 'conflict';
    }
    const data=await change(db,key,local=>{
      if(!local||(!local.pending&&local.base!==undefined))return;
      const pending=local.pending||crypto.randomUUID();
      return {...local,pending,sent:pending};
    });
    if(!data?.pending)return 'saved';
    const state=await encodeGame(gameId,data);
    const reply=await client.writeMyCloudCheckpoint({...scope,expectedRevision:data.base??0,
      actionId:data.pending,schemaVersion:2,state});
    let revision=reply.data?.revision;
    if(reply.status==='refresh-save'){
      const remote=await get();
      if(remote.action_id!==data.pending)return 'conflict';
      revision=remote.revision;
    }else if(reply.status!=='accepted')return 'pending';
    const updated=await change(db,key,local=>{
      if(local?.sent!==data.pending)return;
      return {...local,base:revision,sent:null,pending:local.pending===data.pending?null:local.pending};
    });
    return updated?.pending?'again':'saved';
  }
  return {pull:()=>lock(pull),push:()=>lock(push)};
}
