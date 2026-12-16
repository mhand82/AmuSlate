import http.server,threading,os,sys
from pathlib import Path
from playwright.sync_api import sync_playwright
class Quiet(http.server.SimpleHTTPRequestHandler):
 def log_message(self,*args):pass
os.chdir(Path(__file__).resolve().parent/'dist')
server=http.server.ThreadingHTTPServer(('127.0.0.1',0),Quiet)
threading.Thread(target=server.serve_forever,daemon=True).start()
root='http://127.0.0.1:%d/'%server.server_port
import uuid,base64,json
from playwright.sync_api import expect
account=str(uuid.uuid4())
token="test."+base64.urlsafe_b64encode(json.dumps({'sub':account}).encode()).decode().rstrip('=')+".test"
cloud={}
offline=set()
dropped=set()
def rpc(route):
 req=route.request
 headers={'Access-Control-Allow-Origin':'*','Access-Control-Allow-Headers':'*','Access-Control-Allow-Methods':'POST, OPTIONS'}
 if req.method=='OPTIONS':return route.fulfill(status=204,headers=headers)
 browser=req.frame.page.context
 if browser in offline:return route.abort()
 op=req.url.split('/')[-1]
 data=req.post_data_json
 g=data.get('p_game_id')
 row=cloud.get(g,dict(game_id=g,revision=0,state=None,schema_version=None,updated_at=None))
 if op=='write_my_cloud_checkpoint':
  if row.get('action_id')!=data['p_action_id']:
   if data['p_expected_revision']!=row['revision']:return route.fulfill(status=409,json={'code':'PT409'},headers=headers)
   row=dict(game_id=g,revision=row['revision']+1,state=data['p_state'],schema_version=2,action_id=data['p_action_id'],updated_at='2026-12-15T03:00:00Z')
   cloud[g]=row
   if browser in dropped:
    dropped.remove(browser)
    return route.abort()
 elif op=='list_my_browser_saves':row=[dict(game_id=k,revision=v['revision'],ended=v['state']['ended'],updated_at=v['updated_at']) for k,v in cloud.items()]
 elif op!='get_my_cloud_checkpoint':return route.fulfill(status=403,json={},headers=headers)
 return route.fulfill(json=row,headers=headers)
with sync_playwright() as pw:
 b=pw.chromium.launch(channel=os.environ.get('BROWSER_CHANNEL'))
 def profile(width):
  ctx=b.new_context(viewport={'width':width,'height':844})
  ctx.route('https://**/*',rpc)
  p=ctx.new_page()
  p.set_default_timeout(5000)
  p.on('pageerror',lambda error:print('ERROR',str(error)[:100],flush=True))
  p.goto(root+'about.html')
  p.evaluate("""async ([accountId,accessToken])=>{
   const config=await (await fetch('/assets/preview-services.json')).json()
   const {browserSession}=await import('/assets/browser-session.mjs')
   await browserSession(config,()=>null,()=>{}).save({accountId,accessToken,refreshToken:'fixture'})
  }""",[account,token])
  return p
 a=profile(1280)
 phone=profile(390)
 def open_game(p,url):
  p.goto(url)
  p.wait_for_function('!document.body.inert')
 def move(p,x,y):
  for pos in [x,y]:p.locator('[data-square="'+pos+'"]').click()
 def status(p,text):expect(p.locator('#save-label')).to_contain_text(text)
 chess=root+'assets/games/group-1/games/chess_game.html'
 open_game(a,chess)
 a.locator('#m-2p').click()
 a.get_by_role('button',name='START MATCH',exact=True).click()
 move(a,'e2','e4')
 status(a,'Cloud saved')
 phone.goto(root+'player.html')
 phone.locator('.continue-games a').first.click()
 status(phone,'Resumed · Cloud')
 assert phone.evaluate("board[4][4]==='P' && turn==='b'")
 offline.add(phone.context)
 move(phone,'e7','e5')
 status(phone,'Device only')
 move(a,'c7','c5')
 status(a,'Cloud saved')
 offline.clear()
 phone.evaluate("window.dispatchEvent(new Event('online'))")
 status(phone,'Review')
 phone.locator('#save-label').click()
 phone.get_by_text('Keep cloud game',exact=False).click()
 status(phone,'Resumed · Cloud')
 assert phone.evaluate("board[3][2]==='p' && board[3][4]===''")
 dropped.add(phone.context)
 move(phone,'g1','f3')
 status(phone,'Device only')
 phone.reload()
 status(phone,'Resumed · Cloud')
 assert phone.evaluate("moves.length===3")
 move(a,'d2','d4')
 status(a,'Review')
 a.locator('#save-label').click()
 a.get_by_text('Keep device game',exact=False).click()
 status(a,'Cloud saved')
 phone.reload()
 status(phone,'Resumed · Cloud')
 assert phone.evaluate("board[4][3]==='P' && moves.length===3")
 offline.add(phone.context)
 move(phone,'d7','d5')
 status(phone,'Device only')
 offline.clear()
 phone.evaluate("window.dispatchEvent(new Event('online'))")
 status(phone,'Cloud saved')
 a.reload()
 status(a,'Resumed · Cloud')
 assert a.evaluate("board[3][3]==='p' && moves.length===4")
 print('cross-device, both conflict choices, retry and lost receipt passed',flush=True)
 for p in sorted(Path('assets/games').rglob('*.html')):
  if p.stem in ('chess_game','tidebreak'):continue  # Tidebreak keeps fleets on the device.
  url=root+p.as_posix()
  open_game(a,url)
  a.evaluate("""()=>{const modal=document.querySelector('#setupModal,#modal-setup,#setup-modal');const btn=[...modal.querySelectorAll('button')].find(b=>/start|deal|begin|play match/.test(b.textContent.trim().toLowerCase())&& /start|init|deal/i.test(b.getAttribute('onclick')));if(btn)btn.click();else{modal.classList.remove('open','active');document.body.click()}}""")
  if p.stem=='sudoku':a.evaluate("notes[0][0].add(7);renderAll()")
  status(a,'Cloud saved')
  open_game(phone,url)
  status(phone,'Resumed · Cloud')
  if p.stem=='sudoku':assert phone.evaluate("notes[0][0].has(7)")
  print('ok',p.stem,flush=True)
 assert len(cloud)==29
 b.close()
server.shutdown()
