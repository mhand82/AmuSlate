import http.server,threading,os,sys
from pathlib import Path
from playwright.sync_api import sync_playwright
class Quiet(http.server.SimpleHTTPRequestHandler):
 def log_message(self,*args):pass
os.chdir(Path(__file__).resolve().parent/'dist')
server=http.server.ThreadingHTTPServer(('127.0.0.1',0),Quiet)
threading.Thread(target=server.serve_forever,daemon=True).start()
root='http://127.0.0.1:%d/'%server.server_port
with sync_playwright() as pw:
 b=pw.chromium.launch(channel=os.environ.get('BROWSER_CHANNEL'))
 context=b.new_context(viewport={'width':390,'height':844})
 context.route('https://**/*',lambda r:r.abort())
 def tab():
  page=context.new_page()
  page.set_default_timeout(3500)
  page.on('pageerror',lambda error:print('ERROR',str(error)[:100],flush=True))
  return page
 page=tab()
 errors=[]
 paths=sorted(Path('assets/games').rglob('*.html'))
 for p in paths:
  if len(sys.argv)>1 and p.stem not in sys.argv[1:]:continue
  try:
   url=root+p.as_posix()
   page.goto(url)
   if p.stem=='tidebreak':
    page.get_by_text('Play computer',exact=True).click()
    page.get_by_text('Shuffle',exact=True).click()
    page.get_by_text('Start battle',exact=True).click()
    page.reload()
    page.get_by_text('Select a square',exact=True).wait_for()
    continue
   page.wait_for_function('!document.body.inert')
   page.evaluate("""()=>{const modal=document.querySelector('#setupModal,#modal-setup,#setup-modal');const btn=[...modal.querySelectorAll('button')].find(b=>/start|deal|begin|play match/.test(b.textContent.trim().toLowerCase())&& /start|init|deal/i.test(b.getAttribute('onclick')));if(btn)btn.click();else{modal.classList.remove('open','active');document.body.click()}}""")
   page.wait_for_function('document.querySelector("#save-label").textContent.includes("Saved")')
   if p.stem=='connect_four_v1':page.locator('.c4-column').first.click()
   if p.stem=='chess_game':page.evaluate('execMove({fr:6,fc:4,tr:4,tc:4})')
   if p.stem=='yahtzee_v1':page.locator('#roll-btn').click()
   page.wait_for_function('document.querySelector("#save-label").textContent.includes("Saved")')
   state=page.evaluate("""async slug=>{
    const db=await new Promise(resolve=>{const r=indexedDB.open('amuslate-local-games');r.onsuccess=()=>resolve(r.result)});
    return new Promise(resolve=>{const q=db.transaction('games').objectStore('games').get(['guest',slug]);q.onsuccess=()=>resolve(JSON.stringify(q.result.state,(k,v)=>v instanceof Set?[...v]:v))})
   }""",p.stem)
   page.close()
   page=tab()
   page.goto(url)
   page.wait_for_function('!document.body.inert')
   label=page.locator('#save-label').text_content()
   assert label.startswith('Resumed'),label
   if p.stem not in ('texas_holdem_v1','chess_game','connect_four_v1','sudoku'):
    assert page.evaluate("""saved=>Object.entries(JSON.parse(saved)).every(([key,value])=>JSON.stringify(eval(key),(k,v)=>v instanceof Set?[...v]:v)===JSON.stringify(value))""",state),'state mismatch'
   if p.stem=='connect_four_v1':
    page.wait_for_function('c4Hist.length===2 && c4Turn===1')
    assert page.evaluate('c4Grid[5][0]')==1
   if p.stem=='chess_game':
    page.wait_for_function("moves.length===2 && turn==='w'")
   if p.stem=='yahtzee_v1':assert page.evaluate('rollsLeft')==1
   if p.stem=='connect_four_v1':
    page.evaluate("()=>{c4Grid=Array.from({length:6},()=>Array(7).fill(0));c4Grid[5][1]=1;c4Grid[5][2]=1;c4Turn=2;aiC4()}")
    assert page.evaluate('c4Grid[5][0]===2 || c4Grid[5][3]===2'),'fork not blocked'
   print('ok',p.stem,flush=True)
  except Exception as e:
   errors.append(p.stem)
   print('FAIL',p.stem,str(e)[:90],page.locator('#save-label').text_content(),flush=True)
 page.goto(root+'player.html')
 page.wait_for_selector('.continue-games a')
 print('library',page.locator('.continue-games a').count(),'failures',errors)
 page.goto(root+'about.html#continue')
 online=page.evaluate("""async ()=>{
   document.body.innerHTML='<form id="invite-form"><select name="game"><option value="connect_four">Connect Four</option></select></form><div id="lobbies"></div>'
   const {createTables}=await import('./assets/tables.mjs')
   const key='amuslate-tables/alpha/open'
   localStorage.setItem(key,'demo')
   const row={id:'demo',version:3,game_slug:'connect_four',status:'active',seat:0,turn:1,opponent:'Tester',actions:[],cells:Array(42).fill(''),info:'saved'}
   let read=false
   const transport=async(_,options)=>{
    const {action,id}=JSON.parse(options.body)
    if(action==='read'&&id==='demo')read=true
    return Response.json(action==='list'?{titles:{connect_four:'Connect Four'},enabled:['connect_four'],rows:[row]}:row)
   }
   const table=createTables({origin:'https://accounts.invalid'},{accountId:'alpha'},transport,()=>false)
   await table.refresh()
   const ok=read && !document.querySelector('.game-page').hidden && location.hash==='#play-connect_four'
   table.stop()
   return ok
 }""")
 print('return to online match',online)
 assert online
 b.close()
 server.shutdown()
 assert not errors
