// Run with Node 24. No live network or mail services.
import assert from 'node:assert/strict';
import {readFileSync} from 'node:fs';
import {stripTypeScriptTypes} from 'node:module';
import {createHash} from 'node:crypto';
import worker from './index.mjs';

let edge, job, pending, allow=true, reject=false, confirmed=0;
const sent=[];
const env={MAILER_KEY:'fixture-only', EMAIL:{async send(message){
  if(reject) throw Error('Recipient not verified');
  sent.push(message);
}}};
globalThis.Deno={env:{get:key=>key==='SUPABASE_URL'?'https://test.invalid':'test-key'},serve:fn=>edge=fn};
globalThis.EdgeRuntime={waitUntil:p=>{job=p}};
const hash=s=>createHash('sha256').update(s).digest('hex');
const source=readFileSync(new URL('../../supabase/functions/beta-access/index.ts',import.meta.url),'utf8')
  .replace(/const fingerprint='[0-9a-f]{64}'/,"const fingerprint='"+hash(env.MAILER_KEY)+"'");
await import('data:application/javascript;base64,'+Buffer.from(stripTypeScriptTypes(source)).toString('base64'));
globalThis.fetch=async (url,options)=>{
  const request=new Request(url,options);
  const path=new URL(url).pathname;
  if(path==='/dispatch') return worker.fetch(request,env);
  if(path==='/functions/v1/beta-access') return edge(request);
  const body=await request.json();
  if(path.endsWith('/queue_beta_email')){
    if(!allow) return Response.json(false);
    pending=body.p_digest;
    return Response.json(true);
  }
  if(path.endsWith('/take_beta_email')){
    if(body.p_digest!==pending) return Response.json(null);
    return Response.json('registered@example.invalid');
  }
  if(path.endsWith('/admin/generate_link')){
    assert.deepEqual(body,{type:'recovery',email:'registered@example.invalid'});
    return Response.json({email:body.email,hashed_token:'a'.repeat(64)});
  }
  if(path.endsWith('/accept_beta_email')){
    assert.equal(body.p_digest,pending);
    pending=null;
    confirmed++;
    return Response.json(null);
  }
  throw Error('Unexpected request');
};
async function submit(){
  job=null;
  const result=await edge(new Request('https://test.invalid/',{
    method:'POST',headers:{origin:'https://amuslate-beta.amuslate-preview.pages.dev','Content-Type':'application/json'},
    body:JSON.stringify({action:'request',email:'entered@example.invalid'})
  }));
  assert.equal(result.status,202);
  assert.equal(await result.text(),'{}');
  await job;
}
await submit();
assert.equal(sent.length,1);
assert.equal(confirmed,1);
assert.equal(sent[0].to,'registered@example.invalid');
for(const field of ['html','text']) assert.ok(sent[0][field].includes('https://amuslate-beta.amuslate-preview.pages.dev/beta-invite.html#reset='+'a'.repeat(64)));
allow=false;
await submit();
assert.equal(job,null);
allow=true;
reject=true;
await submit();
assert.equal(confirmed,1);
assert.ok(pending);
assert.equal(sent.length,1);
assert.equal((await edge(new Request('https://test.invalid/',{method:'POST',headers:{'X-Mailer-Key':'wrong'}}))).status,403);
console.log('Mail routing, private recipient, reset URL, throttling, failed delivery and worker authentication passed.');
