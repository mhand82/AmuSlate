import test from 'node:test';
import assert from 'node:assert/strict';
import gate from '../beta/entry.mjs';

const origin='https://example.test';
const email='invited@example.test';
const game='/assets/games/tidebreak.html';
const headers={'Cf-Access-Jwt-Assertion':'test-assertion'};
const env={ASSETS:{fetch:async()=>new Response('asset')}};
const get=(path,cookie='')=>gate.fetch(new Request(origin+path,{headers:{...headers,Cookie:cookie}}),env);
const post=(data,from=origin)=>gate.fetch(new Request(origin+'/entry',{method:'POST',
  headers:{...headers,Origin:from,'Content-Type':'application/json',Authorization:'Bearer user.session.token'},
  body:JSON.stringify(data)}),env);

test('deny direct games, alternate URLs, library, homepage and matches before login',async()=>{
  for(const path of [game,'/player','/player.html','/','/matches','/assets/games/sudoku','/assets%2fgames%2fsudoku.html','/assets/console-tour.html','/admin']) {
    const res=await get(path);
    assert.equal(res.status,303);
    assert.equal(res.headers.get('location'),'/welcome');
  }
  assert.equal((await gate.fetch(new Request(origin+game),env)).status,403);
  assert.equal((await post({action:'create'},'https://other.test')).status,403);
  assert.equal((await get('/welcome')).status,200);
  assert.equal((await get('/beta-invite')).status,200);
});
test('identity comes from Access and the server alone sets the session cookie',async t=>{
  t.mock.method(globalThis,'fetch',async (_,opts)=>{
    assert.equal(opts.headers['x-beta-assertion'],'test-assertion');
    const data=JSON.parse(opts.body);
    assert.equal(data.email,undefined);
    if(data.action==='create') return Response.json({},{status:201});
    assert.equal(data.access,'user.session.token');
    return Response.json({state:'ready'});
  });
  assert.equal((await post({action:'create',email,password:'test-only'})).status,201);
  const res=await post({action:'verify'});
  assert.equal(res.status,204);
  const cookie=res.headers.get('set-cookie');
  assert.match(cookie,/HttpOnly; Secure; SameSite=Lax/);
  const page=await get(game,cookie.split(';')[0]);
  assert.equal(await page.text(),'asset');
  assert.match(page.headers.get('cache-control'),/no-store/);
  assert.match((await post({action:'logout'})).headers.get('set-cookie'),/Max-Age=0/);
});
test('reject stale, mismatched, unlinked or unavailable sessions without serving game bytes',async t=>{
  const cookie='__Host-amuslate=bad';
  for(const status of [401,403,503,200]){
    const mock=t.mock.method(globalThis,'fetch',async()=>Response.json({state:'login'},{status}));
    assert.ok([303,503].includes((await get(game,cookie)).status));
    mock.mock.restore();
  }
  t.mock.method(globalThis,'fetch',async()=>{throw Error()});
  assert.equal((await get(game,cookie)).status,503);
});

test('only the signed-in beta origin can forward trail turns',async t=>{
 const request=(from=origin,cookie='__Host-amuslate=verified.token.example')=>
  gate.fetch(new Request(origin+'/trail',{method:'POST',body:'{"op":"host"}',
    headers:{...headers,Origin:from,Cookie:cookie,'Content-Type':'application/json'}}),env);
 let calls=0;
 t.mock.method(globalThis,'fetch',async(url,options)=>{
   calls++;
   assert.ok(url.endsWith('/functions/v1/moonshine'));
   assert.equal(options.headers.Authorization,'Bearer verified.token.example');
   assert.equal(options.headers['x-beta-assertion'],'test-assertion');
   return Response.json({i:0});
 });
 assert.equal((await request('https://other.invalid')).status,403);
 assert.equal((await request(origin,'')).status,403);
 assert.equal(calls,0);
 assert.deepEqual(await (await request()).json(),{i:0});
 assert.equal(calls,1);
});
