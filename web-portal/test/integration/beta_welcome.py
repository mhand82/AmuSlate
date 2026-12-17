"""Test the generated welcome screen with synthetic addresses. No external calls."""
from pathlib import Path
import json
import os
import subprocess
from playwright.sync_api import sync_playwright, expect

root = Path(__file__).resolve().parents[2]
pages = json.loads(subprocess.check_output(['node', '--input-type=module', '-e', """
import worker from './beta/entry.mjs'
const pages={}
for (let url of ['/welcome','/entry.mjs']) {
 const res=await worker.fetch(new Request('https://fixture.invalid'+url,{headers:{'Cf-Access-Jwt-Assertion':'fixture'}}),{})
 pages[url]=(await res.text()).replaceAll('__BETA_ORIGIN__','https://fixture.invalid')
}
console.log(JSON.stringify(pages))
"""], cwd=root))
with sync_playwright() as pw:
    browser = pw.chromium.launch(executable_path=os.getenv('AMUSLATE_CHROME'))
    for size in (320,1280):
        for case in ('create','login','blocked','interrupted','storage','reset'):
            page=browser.new_page(viewport={'width':size,'height':800})
            page.set_default_timeout(4000)
            calls=[]
            errors=[]
            page.on('pageerror',lambda e:errors.append(str(e)))
            def serve(route):
                req=route.request
                path=req.url.split('.invalid')[-1]
                assert req.url.startswith('https://fixture.invalid/')
                if path in pages:
                    return route.fulfill(body=pages[path],content_type='text/html' if path=='/welcome' else 'text/javascript')
                if path=='/assets/preview-services.json':
                    return route.fulfill(json=dict(origin='https://fixture.invalid',inviteOnly=True,key='fixture'))
                if path in ['/assets/browser-session.mjs','/assets/session-fetch.mjs']:
                    return route.fulfill(body=(root/'src'/path[1:]).read_text(),content_type='text/javascript')
                if path=='/entry':
                    action=req.post_data_json['action']
                    calls.append(action)
                    if action=='status':
                        return route.fulfill(status=403 if case=='blocked' else 200,json=dict(email='tester@example.invalid',state='create' if case in ('create','interrupted') else 'login'))
                    return route.fulfill(status=201 if action=='create' else 204)
                if path.startswith('/auth/v1/token'):
                    calls.append('token')
                    if case=='interrupted' and calls.count('token')==1:
                        return route.fulfill(status=503,json={})
                    return route.fulfill(json=dict(user=dict(id='test'),access_token='test',refresh_token='test'))
                if path=='/functions/v1/beta-access':
                    calls.append('reset')
                    return route.fulfill(json={})
                assert path=='/matches'
                route.fulfill(body='Signed in',content_type='text/html')
            page.route('**/*',serve)
            if case=='storage':
                page.add_init_script("Object.defineProperty(navigator,'locks',{value:null})")
            page.goto('https://fixture.invalid/welcome')
            if case=='blocked':
                expect(page.locator('#notice')).to_contain_text('no active Amuslate invitation')
                expect(page.locator('form')).to_be_hidden()
            elif case=='reset':
                page.locator('#reset').click()
                expect(page.locator('#notice')).to_contain_text('Reset requested')
                assert 'reset' in calls
            else:
                page.locator('#show').click()
                expect(page.locator('#password')).to_have_attribute('type','text')
                page.locator('#show').click()
                page.locator('#password').fill('fixture-only')
                page.locator('#submit').click()
                if case=='interrupted':
                    expect(page.locator('#notice')).to_contain_text('Account created')
                    page.locator('#submit').click()
                if case=='storage':
                    expect(page.locator('#notice')).to_contain_text('Allow site storage')
                    assert calls[-1]=='logout'
                else:
                    page.wait_for_url('**/matches#account')
                    assert 'verify' in calls and calls.count('create')==int(case in ('create','interrupted'))
            assert not errors, errors
            assert page.evaluate('document.documentElement.scrollWidth<=innerWidth')
            page.close()
            print(size,case)
    browser.close()
