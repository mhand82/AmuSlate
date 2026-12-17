"""Browser contract tests. Only synthetic accounts, no hosted requests."""
import base64
import re
import json
import threading
from functools import partial
from http.server import SimpleHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from urllib.parse import urlsplit, parse_qs
from playwright.sync_api import sync_playwright, expect

root = Path(__file__).resolve().parents[2] / "dist"
server = ThreadingHTTPServer(("127.0.0.1", 0), partial(SimpleHTTPRequestHandler, directory=str(root)))
threading.Thread(target=server.serve_forever, daemon=True).start()
origin = f"http://127.0.0.1:{server.server_port}/"
uid = "10000000-0000-4000-8000-000000000001"
token = "x." + base64.urlsafe_b64encode(json.dumps({"sub": uid}).encode()).decode().rstrip("=") + ".x"
board = dict(game_id="connect_four", engine_id="connect_four", rules_version=1, version=3,
             match_id=uid, status="active", active_seat=0, your_seat=0, public_state={"board":[0]*42},
             seats=[dict(seat_index=0, display_name="Beta User 1", status="active"),
                    dict(seat_index=1, display_name="Beta Test Bot", status="active", is_ai=True)])

def exercise(browser, width):
    context = browser.new_context(viewport={"width":width,"height":820})
    context.grant_permissions(["clipboard-read","clipboard-write"],origin=origin)
    page = context.new_page()
    page.set_default_timeout(5500)
    errors, calls = [], []
    page.on("pageerror", lambda err: errors.append(str(err)))
    owner = False
    progress = {}
    reject_once = False
    expired = []
    updates = [dict(match_id=str(i),game_id="connect_four",version=i,kind=k,opponent="Beta User 2")
               for i,k in enumerate(["invitation","accepted","move"],1)]
    question = dict(id=1,revision=1,kind="rating",choices=[],activity="welcome",active=True,
                    prompt="How easy was navigation?",token=uid,notice="Private from other testers.",
                    responses=1,shown=1,average=4,percentages={"4":100})
    def api(route):
        nonlocal owner, reject_once
        req = route.request
        method = urlsplit(req.url).path.split("/")[-1]
        args = req.post_data_json or {}
        calls.append((method,args))
        if method=="beta-access":
            route.fulfill(status=201 if args["action"]=="activate" else 202,json={},
                          headers={"Access-Control-Allow-Origin":"*"})
            return
        if method=="token" and "refresh_token" in args:
            assert args["refresh_token"]=="fixture-refresh"
            route.fulfill(status=200,json=dict(access_token=token,refresh_token="rotated",user=dict(id=uid)),
                          headers={"Access-Control-Allow-Origin":"*"})
            return
        if method=="activate_beta_identity" and reject_once:
            reject_once = False
            route.fulfill(status=401,json={},headers={"Access-Control-Allow-Origin":"*"})
            return
        if method=="token":
            owner = args["email"]=="owner@example.invalid"
        if method=="beta_round1" and args:
            progress[args["p_item"]] = args["p_value"]
        if method=="round1_invitations":
            assert owner
            action=args["p_action"]
            if action!="list":
                assert args["p_number"]==1 and args["p_address"]=="private@example.invalid"
            status={"list":"Not issued","send":"Queued","revoke":"Revoked"}.get(action,"Pending")
            secret="v2_"+("a" if action=="generate" else "b")*64 if status=="Pending" else None
            route.fulfill(json=dict(token=secret,testers=[dict(number=1,address="private@example.invalid",
                status=status,expires="2099-01-01T12:00:00Z" if secret else None)]),
                headers={"Access-Control-Allow-Origin":"*"})
            return
        answers = {
            "list_my_browser_saves":[],
            "get_my_cloud_checkpoint":dict(game_id=args.get("p_game_id"),revision=0,
                state=None,schema_version=None,action_id=None,updated_at=None),
            "beta_reset_inbox":[] if args.get("p_close") else [dict(id=uid,label="Beta User 1",address="private@example.invalid",requested="2026-01-01")],
            "beta_lobby_overview":dict(players=["Beta User 1","Beta User 2","Beta Test Bot","someone@example.invalid"],
                                       games=["connect_four"], updates=updates),
            "beta_round1":progress,
            "beta_round1_progress":[dict(label="Beta User 1",active=True,answers=progress)],
            "verify":dict(access_token=token,user=dict(email="tester@example.invalid")), "user":True,
            "token":dict(access_token=token,refresh_token="fixture-refresh",user=dict(id=uid,email=args.get("email"))), "logout":True,
            "activate_beta_identity":"Amuslate Admin" if owner else "Beta User 1",
            "get_my_account":dict(account_id=uid) if owner else None,
            "register_player_account":dict(account_id=uid),"reserve_beta_tester":"Beta User 5",
            "find_player_by_username":dict(account_id="10000000-0000-4000-8000-000000000002",is_ai=args.get("p_username")=="Beta Test Bot"),
            "create_match":dict(action_id=args.get("p_action_id"),match_id=uid),"get_my_recovery_controls":[],
            "get_my_catalog_controls":[] if owner else None,"list_my_connect_four_lobbies":[],
            "list_authoritative_matches":[board],"get_authoritative_match":board,"read_my_match_messages":[],
            "next_beta_question":None if owner else question,
            "answer_beta_question":uid, "submit_beta_feedback":args.get("p_request_id"),
            "manage_beta_feedback":dict(questions=[question],responses=[
                dict(label="Beta User 1",decision=a["p_decision"],id=1,revision=1,responded="2026-01-01")
                for k,a in calls if k=="answer_beta_question" and a["p_decision"] in ("skip","later")
            ],limits=dict(daily=args.get('p_daily',-1),minutes=args.get('p_minutes',0)),
                roster=[dict(number=1,label="Beta User 1",address="private@example.invalid")],
                voluntary=[dict(id=2,label="Beta User 1",address="private@example.invalid",category="Gameplay",
                  submitted_at="2026-01-01",comment="<img src=x onerror=alert(1)>",reviewed=args.get("p_reviewed",False))]),
            "save_beta_question":question,"export_beta_feedback":"Identity,Email"
        }
        if method not in answers or (method in ("manage_beta_feedback","export_beta_feedback","save_beta_question","reserve_beta_tester") and not owner):
            errors.append(method)
            route.fulfill(status=403,json={})
            return
        route.fulfill(status=200,body=json.dumps(answers[method]),content_type="application/json",
                      headers={"Access-Control-Allow-Origin":"*"})
    page.route("https://accounts.invalid/**",api)
    context.route("**/entry",lambda route: route.fulfill(status=204))
    find = page.locator
    def login(user):
        expect(find("#credentials")).not_to_have_attribute("inert", "")
        find("#credentials [name=email]").fill(user+"@example.invalid")
        find("#credentials [name=password]").fill("fixture-only")
        find("#credentials [value=login]").click()
        if "#beta-admin" in page.url and user == "tester":
            expect(find("#online-status")).to_contain_text("restricted")
        else:
            expect(find("#member")).to_be_visible()
    def fits():
        assert page.evaluate("document.documentElement.scrollWidth <= innerWidth"), width
    try:
        page.goto(origin)
        expect(find("nav #beta-signout")).to_have_count(0)
        expect(find("figcaption")).to_have_text("Amuslate Console coming soon")
        sizes = find(".door").evaluate_all("items => items.map(el => [el.offsetWidth,el.offsetHeight])")
        assert len(sizes)==2 and all(abs(a-b)<=1 for a,b in zip(*sizes)), sizes
        fits()
        page.get_by_role("link",name="About",exact=True).click()
        expect(find("#questions-title")).to_have_text("Q&A")
        fits()
        page.goto("about:blank")
        page.goto(origin+"beta-invite.html#invite="+"x"*48)
        password = find("#beta-invite-form input")
        expect(password).to_have_attribute("minlength","8")
        password.fill("Test123")
        find("#beta-invite-form button").click()
        assert password.evaluate("input => input.validity.tooShort")
        assert not any(name=="verify" for name, args in calls)
        password.fill("Test1234")
        assert "#" not in page.url
        find("#beta-invite-form button").click()
        expect(find("#beta-invite-status")).to_contain_text("account is ready")
        page.goto("about:blank")
        page.goto(origin+"beta-invite.html#invite=v2_"+"a"*64)
        find("#beta-invite-form input").fill("FixtureOnly123")
        find("#beta-invite-form button").click()
        expect(find("#beta-invite-status")).to_contain_text("account is ready")
        assert calls[-1][1]["action"]=="activate" and "#" not in page.url
        page.goto("about:blank")
        page.goto(origin+"beta-invite.html#reset="+"b"*64)
        find("#beta-invite-form input").fill("NewFixtureOnly123")
        page.get_by_text("Reset password",exact=True).click()
        expect(find("#beta-invite-status")).to_contain_text("Password changed")
        assert any(k=="verify" and a["type"]=="recovery" for k,a in calls)
        page.goto(origin+"player.html")
        expect(find('#practice-table, #profile-form, a[href="#practice-table"]')).to_have_count(0)
        expect(find(".console-shelf a")).to_have_count(31)
        expect(find(".console-shelf .game-icon")).to_have_count(31)
        expect(find(".console-shelf li:visible")).to_have_count(31)
        page.wait_for_function("""() => [...document.querySelectorAll('.console-shelf svg')]
            .every(icon => icon.getBBox().width > 0 && icon.getBBox().height > 0)""",timeout=5000)
        fits()
        for index in [0,1,2,3,4,9,12,30]:
            find(".favorite-game").nth(index).click()
        page.get_by_role("button",name="Favorites",exact=True).click()
        expect(find(".console-shelf li:visible")).to_have_count(8)
        expect(find(".library-group:visible")).to_have_count(3)
        page.get_by_role("button",name="All games",exact=True).click()
        expect(find(".console-shelf li:visible")).to_have_count(31)
        expect(find('#library a[href$="/tictactoe_v1.html"]')).to_be_visible()
        fits()
        page.goto(origin+"admin.html")
        expect(find(".admin-nav")).to_be_hidden()
        assert "private@example.invalid" not in page.content()
        find("#account-link").click()
        expect(find("#matches-title")).to_have_text("My account")
        expect(find("#account-help")).to_be_visible()
        find("#forgot-password").click()
        find("#reset-form input").fill("tester@example.invalid")
        find("#reset-form .primary").click()
        expect(find("#reset-status")).to_contain_text("accounts@beta.amuslate.com")
        assert calls[-1][1]==dict(action="request",email="tester@example.invalid")
        fits()
        find("#reset-close").click()
        login("tester")
        expect(find(".admin-nav")).to_be_hidden()
        expect(find("#profile")).to_be_hidden()
        expect(find("dialog[open]")).to_be_visible()
        page.get_by_text("Mark done",exact=True).click()
        expect(find("dialog section")).to_contain_text("Saved. Next up")
        assert progress=={"c6":"done"}
        find('dialog input[value="4"]').check()
        find("dialog textarea").fill("Good")
        find("dialog[open] .primary").click()
        expect(find("dialog[open]")).to_have_count(0)
        assert calls[-1][1]["p_answer"]==["4"] and calls[-1][1]["p_comment"]=="Good"
        expect(find("#account-email")).to_have_text("tester@example.invalid")
        expect(find("#account-type")).to_have_text("Beta player")
        expect(find("#account-dashboard")).to_be_hidden()
        find(".round-one > summary").click()
        expect(find(".round-one input")).to_have_count(5)
        first = find(".round-one input").first
        expect(first).to_be_checked()
        expect(find(".round-one > summary")).to_contain_text("1/5")
        first.uncheck()
        expect(find(".round-one > summary")).to_contain_text("0/5")
        first.check()
        for box in find(".round-one input").all()[1:]: box.check()
        find(".round-one select").first.select_option("5")
        expect(find(".round-one > summary")).to_contain_text("5/5 tasks · Rating saved · Complete")
        find(".round-one details summary").last.click()
        find(".round-one textarea").first.fill("Round one response")
        find(".round-one button").filter(has_text="Save answer").first.click()
        expect(find(".round-one details summary").last).to_contain_text("Saved")
        fits()
        find(".round-one > summary").click()
        expect(find("#online-games")).to_be_hidden()
        fits()
        find("#matches-link").click()
        expect(find("#account-email")).to_be_hidden()
        expect(find("#beta-signout")).to_be_hidden()
        expect(find("#match-count")).to_have_text("3")
        expect(find("#update-list")).to_contain_text("New invitation from Beta User 2")
        expect(find("#update-list")).to_contain_text("Invitation accepted by Beta User 2")
        expect(find("#update-list")).to_contain_text("New move by Beta User 2")
        find(".masthead .brand").click()
        expect(find("#intro")).to_be_visible()
        expect(find("#match-count")).to_be_visible()
        updates.pop()
        find('nav a[href="about.html"]').click()
        expect(find("#questions")).to_be_visible()
        expect(find("#match-count")).to_have_text("2")
        find('nav a[href="player.html"]').click()
        expect(find(".library-filters")).to_be_visible()
        expect(find("#match-count")).to_have_text("2")
        fits()
        page.go_back()
        expect(find("#questions")).to_be_visible()
        find("#account-link").click()
        expect(find("#account-email")).to_have_text("tester@example.invalid")
        expect(find("#match-count")).to_have_text("2")
        find("#matches-link").click()
        assert sum(k=="token" for k,_ in calls)==1
        expect(find("#player-field option")).to_have_text(["Choose a player","Beta User 2"])
        find("#player-field select").select_option(label="Beta User 2")
        find("#game-field select").select_option(label="Connect Four")
        updates.clear()
        find("#invite-form button").click()
        expect(find("dialog[open]")).to_be_visible()
        page.get_by_text("Skip",exact=True).click()
        expect(find("dialog[open]")).to_have_count(0)
        expect(find("#match-count")).to_be_hidden()
        assert any(k=="find_player_by_username" and a["p_username"]=="Beta User 2" for k,a in calls)
        assert any(k=="create_match" and a["p_game_id"]=="connect_four" for k,a in calls)
        fits()
        page.once("dialog", lambda dialog: dialog.accept())
        find("#beta-bot").click()
        expect(find("dialog[open]")).to_be_visible()
        page.get_by_text("Skip",exact=True).click()
        expect(find("dialog[open]")).to_have_count(0)
        assert calls[-1][1]["p_decision"]=="skip"
        assert any(k=="create_match" for k,a in calls)
        find("#match-list button").click()
        expect(find("#online-board button")).to_have_count(7)
        expect(find("dialog[open]")).to_have_count(0)
        fits()
        find("#back-to-matches").click()
        expect(find("dialog[open]")).to_be_visible()
        page.get_by_text("Not Now",exact=True).click()
        expect(find("dialog[open]")).to_have_count(0)
        assert calls[-1][1]["p_decision"]=="later"
        assert not any("quit" in name or "cancel" in name for name,args in calls)
        for kind, choices, expected in [
            ("yes_no",[],["Yes"]), ("ab",["Left","Right"],["Right"]),
            ("single",["A","B"],["B"]), ("multiple",["X","Y"],["X","Y"]), ("written",[],[])
        ]:
            question.update(kind=kind,choices=choices)
            find("#match-list button").click()
            expect(find("#online-board button")).to_have_count(7)
            expect(find("dialog[open]")).to_have_count(0)
            find("#back-to-matches").click()
            expect(find("dialog[open]")).to_be_visible()
            for value in expected:
                find(f'dialog input[value="{value}"]').check()
            find("dialog textarea").fill("A comment")
            find("dialog[open] .primary").click()
            expect(find("dialog[open]")).to_have_count(0)
            assert calls[-1][1]["p_answer"]==expected
            assert calls[-1][1]["p_comment"]=="A comment"
        question.update(kind="rating",choices=[])
        find("#account-link").click()
        find("#beta-feedback summary").click()
        find("#beta-feedback select").select_option(label="Gameplay")
        find("#beta-feedback textarea").fill("A report")
        find("#beta-feedback button").click()
        expect(find("#beta-feedback-status")).to_contain_text("Thank you")
        page.goto(origin+"matches.html#account")
        expect(find("#account-email")).to_have_text("tester@example.invalid")
        expect(find("#member")).not_to_have_attribute("inert","")
        reject_once = True
        page.reload()
        expect(find("#account-email")).to_have_text("tester@example.invalid")
        updates.append(dict(match_id="42",game_id="connect_four",version=1,kind="move",opponent="Beta User 2"))
        other = page.context.new_page()
        other.route("https://accounts.invalid/**",api)
        other.goto(origin+"about.html")
        expect(other.locator("#match-count")).to_have_text("1")
        other.locator('nav a[href="player.html"]').click()
        expect(other.locator("#match-count")).to_have_text("1")
        other.locator('#library a[href$="/chess_game.html"]').click()
        other.wait_for_url("**/chess_game.html")
        other.go_back()
        other.locator("#account-link").click()
        expect(other.locator("#account-email")).to_have_text("tester@example.invalid")
        assert sum(k=="token" and "email" in a for k,a in calls)==1
        assert sum(k=="token" and "refresh_token" in a for k,a in calls)==1
        # Leave one refresh in flight, then log out the same session from the first tab.
        other.route("**/auth/v1/token**", lambda route: expired.append(route))
        reject_once = True
        other.reload(wait_until="commit")
        for _ in range(80):
            if expired: break
            other.wait_for_timeout(50)
        assert expired
        find("#logout").click()
        expect(find("#credentials")).to_be_visible()
        try:
            expired[0].fulfill(status=200,json=dict(access_token=token,refresh_token="late",user=dict(id=uid)),
                               headers={"Access-Control-Allow-Origin":"*"})
        except Exception as err:
            assert "closed" in str(err) or "Invalid InterceptionId" in str(err)

        expect(other.locator("#credentials")).to_be_visible()
        other.reload()
        expect(other.locator("#credentials")).to_be_visible()
        expect(other.locator("#match-count")).to_be_hidden()
        other.close()
        updates.clear()
        page.goto(origin+"matches.html#beta-admin")
        login("tester")
        expect(find("#online-status")).to_contain_text("restricted")
        find("#account-link").click()
        expect(find(".round-one > summary")).to_contain_text("5/5 tasks · Rating saved · Complete")
        expect(find("#beta-admin")).to_be_hidden()
        find("#logout").click()
        find("#account-link").click()
        login("owner")
        expect(find(".admin-nav")).to_be_visible()
        expect(find("#account-type")).to_have_text("Site owner")
        expect(find("dialog[open]")).to_have_count(0)
        find("#account-dashboard").click()
        expect(find("#beta-admin")).to_be_visible()
        page.get_by_text("Password resets",exact=True).click()
        expect(find("#beta-admin")).to_contain_text("private@example.invalid")
        page.get_by_text("Close request",exact=True).click()
        expect(find("#beta-admin")).to_contain_text("No pending password resets")
        page.get_by_text("Round 1",exact=True).click()
        expect(find("#beta-admin .round-one > summary")).to_contain_text("5/5 tasks · Rating saved · Complete")
        find("#beta-admin .round-one > summary").click()
        find("#beta-admin .round-one details summary").last.click()
        expect(find("#beta-admin .round-one")).to_contain_text("Round one response")
        fits()
        page.get_by_text("Questions",exact=True).click()
        fits()
        page.get_by_text("Edit",exact=True).click()
        find(".beta-editor textarea").first.fill("Revised")
        find(".beta-editor .primary").click()
        expect(find(".beta-editor")).to_have_count(0)
        assert any(k=="save_beta_question" and a["p_revision"]==1 for k,a in calls)
        page.get_by_text("Results",exact=True).click()
        expect(find("#beta-admin")).to_contain_text("Average 4")
        page.get_by_text("Inbox",exact=True).click()
        expect(find("#beta-admin img")).to_have_count(0)
        page.get_by_text("Mark reviewed",exact=True).click()
        expect(page.get_by_text("Mark unreviewed",exact=True)).to_be_visible()
        page.get_by_text("Prompt history",exact=True).click()
        expect(find("#beta-admin")).to_contain_text("Beta User 1 · Skipped")
        expect(find("#beta-admin")).to_contain_text("Beta User 1 · Not Now")
        page.get_by_text("Frequency",exact=True).click()
        expect(find('#beta-admin input[type=number]').first).to_have_value("-1")
        expect(find('#beta-admin input[type=number]').last).to_have_value("0")
        find('#beta-admin input[type=number]').first.fill("2")
        find('#beta-admin input[type=number]').last.fill("60")
        page.get_by_text("Save frequency",exact=True).click()
        expect(find("#member")).not_to_have_attribute("inert","")
        assert any(k=="manage_beta_feedback" and a=={"p_daily":2,"p_minutes":60} for k,a in calls)
        page.get_by_text("Testers",exact=True).click()
        expect(find("#beta-admin")).to_contain_text("private@example.invalid")
        page.once("dialog",lambda d:d.accept())
        page.get_by_text("Send invite",exact=True).click()
        expect(find("#beta-admin")).to_contain_text("Queued")
        page.once("dialog",lambda d:d.accept())
        page.get_by_text("Cancel invite",exact=True).click()
        expect(find("#beta-admin")).to_contain_text("Revoked")
        page.get_by_text("Manual delivery",exact=True).click()
        page.get_by_text("Generate invitation",exact=True).click()
        expect(find("#beta-admin")).to_contain_text("Pending · Expires")
        page.get_by_label("First name for email").fill("Caleb")
        page.get_by_text("Copy activation link",exact=True).click()
        expect(find("#beta-admin")).to_contain_text("Copied.")
        link=origin+"beta-invite.html#invite=v2_"+"a"*64
        assert page.evaluate("navigator.clipboard.readText()")==link
        mail=urlsplit(page.get_by_text("Open email app",exact=True).get_attribute("href"))
        assert mail.scheme=="mailto" and mail.path=="private@example.invalid"
        query=parse_qs(mail.query)
        assert "Round 1" in query["subject"][0] and "Hi Caleb," in query["body"][0] and link in query["body"][0]
        page.get_by_text("Copy invitation email",exact=True).click()
        page.wait_for_function("async () => (await navigator.clipboard.readText()).includes('Hi Caleb,')")
        assert link in page.evaluate("navigator.clipboard.readText()")
        fits()
        for action in ("Regenerate","Revoke"):
            page.once("dialog", lambda dialog: dialog.accept())
            page.get_by_text(action+" invitation" if action=="Regenerate" else "Cancel invite",exact=True).click()
            if action=="Regenerate":
                expect(page.get_by_text("Open email app",exact=True)).to_have_attribute("href",re.compile("b{64}"))
        expect(find("#beta-admin")).to_contain_text("Revoked")
        expect(page.get_by_text("Open email app",exact=True)).to_have_count(0)
        fits()
        find('#beta-admin input[type=email]').fill("new@example.invalid")
        page.get_by_text("Reserve tester number",exact=True).click()
        expect(find("#online-status")).to_contain_text("Beta User 5 is reserved")
        with page.expect_download() as download:
            page.get_by_text("Export CSV",exact=True).click()
        assert download.value.path().read_text()=="Identity,Email"
        find("#account-link").click()
        find("#logout").click()
        expect(find(".admin-nav")).to_be_hidden()
        assert "private@example.invalid" not in page.content()
        expect(find("#account-email")).to_be_empty()
        find("#account-link").click()
        expect(find("#match-count")).to_be_hidden()
        expect(find("#player-field option")).to_have_count(1)
        page.route("**/cdn-cgi/access/logout", lambda route: route.fulfill(status=200, content_type="text/plain", body="Signed out"))
        page.once("dialog", lambda dialog: dialog.dismiss())
        find("#beta-signout").click()
        expect(find("#beta-signout")).to_be_visible()
        page.once("dialog", lambda dialog: dialog.accept())
        find("#beta-signout").click()
        expect(page).to_have_url(origin+"cdn-cgi/access/logout")
        page.goto(origin+"assets/games/group-1/games/chess_game.html")
        if width == 390:
            find("#m-2p").click()
        page.get_by_role("button", name="START MATCH", exact=True).click()
        find('[data-square="e2"]').click()
        find('[data-square="e4"]').click()
        expect(find('[data-square="e4"]')).to_have_attribute("aria-label","e4, white pawn")
        if width == 390:
            expect(find("#turnText")).to_have_text("BLACK TO MOVE")
            find('[data-square="e7"]').click()
            find('[data-square="e5"]').click()
            expect(find('[data-square="e5"]')).to_have_attribute("aria-label","e5, black pawn")
        expect(find("#turnText")).to_have_text("WHITE TO MOVE")
        assert not errors, errors
    finally:
        print(width, [k for k,a in calls], errors, find("#online-status").all_text_contents())
        context.close()

with sync_playwright() as pw:
    browser = pw.chromium.launch()
    for width in (390,1280):
        exercise(browser,width)
    browser.close()
server.shutdown()
