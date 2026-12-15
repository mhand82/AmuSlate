import http.server,threading,os,sys
from pathlib import Path
from playwright.sync_api import sync_playwright
class Quiet(http.server.SimpleHTTPRequestHandler):
 def log_message(self,*args):pass
os.chdir(Path(__file__).resolve().parent/'dist')
server=http.server.ThreadingHTTPServer(('127.0.0.1',0),Quiet)
threading.Thread(target=server.serve_forever,daemon=True).start()
root='http://127.0.0.1:%d/'%server.server_port
import tempfile
with tempfile.TemporaryDirectory() as profile,sync_playwright() as pw:
 def launch():
  ctx=pw.chromium.launch_persistent_context(profile,channel=os.environ.get('BROWSER_CHANNEL'),viewport={'width':1280,'height':800})
  ctx.route('https://**/*',lambda r:r.abort())
  ctx.set_default_timeout(6000)
  return ctx
 def open_game(ctx):
  page=ctx.new_page()
  page.goto(root+'assets/games/group-1/games/chess_game.html')
  page.wait_for_function('!document.body.inert')
  return page
 def account(ctx,name):
  page=ctx.new_page()
  page.goto(root+'about.html')
  page.evaluate("""async name=>{
   const config=await (await fetch('/assets/preview-services.json')).json()
   const {browserSession}=await import('/assets/browser-session.mjs')
   await browserSession(config,()=>null,()=>{}).save({accountId:name,accessToken:'test.'+btoa(JSON.stringify({sub:name})).replace(/=+$/,'')+'.test',refreshToken:'fixture'})
  }""",name)
  page.close()
 ctx=launch()
 account(ctx,'11111111-1111-4111-8111-111111111111')
 p=open_game(ctx)
 p.locator('#m-2p').click()
 p.get_by_role('button',name='START MATCH',exact=True).click()
 def move(p,a,b):
  for sq in [a,b]:p.locator('[data-square="'+sq+'"]').click()
  p.wait_for_function("document.querySelector('#save-label').textContent.includes('Device only')")
 move(p,'e2','e4')
 ctx.close()
 ctx=launch()
 p=open_game(ctx)
 assert p.evaluate("board[4][4]==='P' && turn==='b' && moves.length===1")
 print('browser restart passed')
 old=open_game(ctx)
 move(p,'e7','e5')
 old.locator('[data-square="c7"]').click()
 old.wait_for_function("document.querySelector('#save-label').textContent.includes('Newer')")
 old.close()
 p.reload()
 p.wait_for_function("moves.length===2")
 assert p.evaluate("board[3][4]==='p' && turn==='w'")
 print('stale copy and reload passed')
 p.close()
 account(ctx,'22222222-2222-4222-8222-222222222222')
 p=open_game(ctx)
 assert p.evaluate("moves.length===0 && document.querySelector('#setupModal').classList.contains('open')")
 p.close()
 account(ctx,'11111111-1111-4111-8111-111111111111')
 p=open_game(ctx)
 assert p.evaluate("moves.length===2")
 print('account switch and return passed')
 ctx.close()
server.shutdown()
