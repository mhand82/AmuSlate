import {testerChecklist, ownerProgress} from './round1.mjs';
const el = (tag, text, cls) => {
  const node = document.createElement(tag);
  if (text != null) node.textContent = text;
  if (cls) node.className = cls;
  return node;
};
const betaLink='https://amuslate-beta.amuslate-preview.pages.dev/';
const oneLink=location.origin+'/'===betaLink;
const id = name => document.getElementById(name);
function button(text, click) {
  const b = el('button', text);
  b.type = 'button';
  b.onclick = click;
  return b;
}
const formats = {rating:'Rating (1–5)',yes_no:'Yes or no',single:'Single choice',multiple:'Multiple choice',written:'Written response',ab:'A/B preference'};
const triggers = {welcome:'First visits',account:'Account activation',return_visit:'Return visits',browse:'Browsing the library',invite:'Invitation sent',resume:'After resuming a match',after_game:'After a game'};
function field(parent, title, tag = 'input', value = '', values) {
  const label = el('label',title);
  const input = el(tag);
  if (values) for (const [key,name] of Object.entries(values)) input.add(new Option(name,key));
  input.value = value ?? '';
  label.append(input);
  parent.append(label);
  return input;
}
function presentQuestion(q, send, done, suggest) {
  const dialog = el('dialog',null,'beta-panel');
  dialog.setAttribute('aria-labelledby','beta-question');
  const form = el('form');
  const title = el('h2',q.prompt);
  title.id = 'beta-question';
  const guide = el('section');
  const task = suggest();
  if (task) {
    const message = el('small','Already tried it?');
    message.setAttribute('role','status');
    const mark = button('Mark done',async()=>{
      if (form.inert) return;
      form.inert=true;
      message.textContent='Saving…';
      try {
        await task.mark();
        mark.remove();
        const next=suggest();
        message.textContent=next?'Saved. Next up — '+next.label:'Saved. Check your rating in My account.';
      } catch {
        message.textContent='Save unconfirmed. Try Mark done again.';
      } finally { form.inert=false; }
    });
    guide.append(el('strong','Round 1 checklist'),el('p',task.label),message,mark);
    form.append(guide,el('hr'));
  }
  form.append(el('small',q.game || 'Optional feedback'),title,
    el('small','The owner can see answers, skips and deferrals. Skip leaves your checklist unchanged.'));
  const controls = el('div',null,'beta-choices');
  const items = q.kind==='rating' ? ['1','2','3','4','5'] : q.kind==='yes_no' ? ['Yes','No'] : q.choices;
  if (q.kind==='multiple') form.append(el('p','Choose all that apply.'));
  if (q.kind==='rating') form.append(el('p','1 is lowest and 5 is highest.'));
  for (const choice of items) {
    const label = el('label');
    const input = el('input');
    input.type = q.kind==='multiple' ? 'checkbox' : 'radio';
    input.name = 'choice';
    input.value = choice;
    label.append(input,choice);
    controls.append(label);
  }
  form.append(controls);
  const comment = field(form,q.kind==='written'?'Your response':'Comment (optional)','textarea');
  comment.maxLength = 2000;
  const message = el('p');
  message.setAttribute('role','status');
  const submit = el('button','Submit','primary');
  const save = async decision => {
    if (form.inert) return;
    const choices = new FormData(form).getAll('choice');
    if (decision==='submit' && (q.kind==='written' ? !comment.value.trim() : !choices.length)) {
      message.textContent = 'Please enter a response.';
      return;
    }
    form.inert = true;
    try {
      await send({p_token:q.token,p_decision:decision,p_answer:decision==='submit'?choices:[],
        p_comment:decision==='submit' ? comment.value.trim() || null : null});
      dialog.close();
    } catch {
      message.textContent = 'Could not confirm your response. Retry or close this question.';
      if (!form.querySelector('[data-close]')) {
        const close = button('Close',()=>dialog.close());
        close.dataset.close = 'true';
        form.append(close);
      }
    } finally { form.inert = false; }
  };
  form.onsubmit = e => { e.preventDefault(); void save('submit'); };
  dialog.oncancel = e => { e.preventDefault(); void save('later'); };
  dialog.onclose = () => { dialog.remove(); done(); };
  form.append(message,submit,button('Not Now',()=>save('later')),button('Skip',()=>save('skip')));
  dialog.append(form);
  document.body.append(dialog);
  dialog.showModal();
  return dialog;
}

function editor(container, q, save) {
  const form = el('form',null,'beta-editor');
  form.append(el('h3',q ? 'Edit question · version '+q.revision : 'New question'));
  const prompt = field(form,'Question','textarea',q?.prompt);
  prompt.maxLength = 500;
  prompt.required = true;
  const kind = field(form,'Response format','select',q?.kind ?? 'rating',formats);
  const choices = field(form,'Choices, one per line','textarea',q?.choices.join('\n'));
  kind.onchange = () => {
    choices.parentElement.hidden = !['ab','single','multiple'].includes(kind.value);
    choices.required = !choices.parentElement.hidden;
  };
  kind.onchange();
  const activity = field(form,'Show after','select',q?.activity ?? 'after_game',triggers);
  const game = field(form,'Game ID (blank for all)','input',q?.game);
  game.placeholder = 'connect_four';
  game.parentElement.append(el('small','Use connect_four for online matches or the library filename without .html for local games.'));
  game.maxLength = 100;
  const active = field(form,'Status','select',q?.active===false?'off':'on',{on:'Active',off:'Retired'});
  const note = el('p');
  note.setAttribute('role','alert');
  form.onsubmit = e => {
    e.preventDefault();
    const options = choices.required ? choices.value.split('\n').map(x=>x.trim()).filter(Boolean) : [];
    if (!prompt.value.trim() || (choices.required && (options.length<2 || options.length>20 ||
       (kind.value==='ab' && options.length!==2) || new Set(options.map(x=>x.toLowerCase())).size!==options.length ||
       options.some(x=>x.length>120)))) {
      note.textContent = 'Enter a question and 2–20 different choices of up to 120 characters. A/B needs exactly two.';
      return;
    }
    save({p_id:q?.id ?? null,p_revision:q?.revision ?? null,p_prompt:prompt.value.trim(),p_kind:kind.value,
      p_choices:options,p_activity:activity.value,p_game:game.value.trim() || null,p_active:active.value==='on'});
  };
  form.append(note,el('button',q?'Save new version':'Create question','primary'),button('Cancel',()=>form.remove()));
  container.replaceChildren(form);
  prompt.focus();
}

function invitationControls(card, tester, client, accepted) {
  const controls = el('div');
  const note = el('p','Checking invitation…');
  note.setAttribute('role','status');
  card.append(controls,note);

  async function change(action) {
    if (controls.inert) return;
    if (['send','resend','deactivate','reset'].includes(action) &&
        !confirm(({send:'Send verification if needed, then a 48-hour invitation to ',resend:'Invalidate the old link and send a new invitation to ',deactivate:'Disable sign-in and remove beta access for ',reset:'Request a password reset email for '})[action]+tester.address+'?')) return;
    if (['regenerate','revoke'].includes(action) &&
        !confirm((action==='revoke'?'Revoke':'Replace')+' the invitation for '+tester.address+'? The previous link will stop working.')) return;
    controls.inert=true;
    note.textContent='Updating invitation…';
    try {
      if(action==='reset'){
        const response=await fetch(client.origin+'/functions/v1/beta-access',{
          method:'POST',credentials:'omit',redirect:'error',signal:AbortSignal.timeout(12000),
          headers:{apikey:client.publishableKey,'Content-Type':'application/json'},
          body:JSON.stringify({action:'request',email:tester.address})
        });
        if(response.status!==202)throw Error();
        note.textContent='Password reset requested. Check Password resets for pending requests.';
        return;
      }
      const data=accepted(await client.round1Invitations(action,tester));
      if (card.isConnected) display(data);
    } catch {
      controls.replaceChildren();
      note.textContent='Could not confirm invitation status. Refresh before trying again.';
    } finally { controls.inert=false; }
  }

  function display({testers,token}) {
    const row=testers.find(r=>r.number===tester.number && r.address===tester.address);
    if (!row) throw Error('Roster changed');
    const {status,expires,address}=row;
    const date=expires && new Date(expires);
    controls.replaceChildren(el('p',status+(date?' · '+(status==='Pending'?'Expires ':'Original expiry ')+date.toLocaleString():'')));
    note.textContent='';
    if (['Removing access','Deactivated'].includes(status)) return;
    if (status==='Activated') {
      controls.append(button('Send password reset',()=>change('reset')),button('Deactivate tester',()=>change('deactivate')));
      return;
    }
    if (oneLink) {
      if (status==='Revoked') {
        note.textContent='Invitation revoked. Restore only if this tester should be allowed to join.';
        controls.append(button('Restore invitation',()=>change('generate')));
        return;
      }
      controls.replaceChildren(el('p','Waiting for account creation'));
      const message='You’re invited to the Amuslate private beta! Open '+betaLink+
        ' and select Send login code using '+address+'. Enter the code, choose an Amuslate password and open your Round 1 checklist under My account.';
      controls.append(button('Copy invitation email',async()=>{
        try {await navigator.clipboard.writeText(message);note.textContent='Copied for '+address+'.';}
        catch {note.textContent=message;}
      }));
      const compose=el('a','Open email app','button');
      compose.href='mailto:'+encodeURIComponent(address)+'?subject=Amuslate%20private%20beta&body='+encodeURIComponent(message);
      controls.append(compose);
      if(status!=='Not issued') controls.append(button('Revoke invitation',()=>change('revoke')));
      else note.textContent='To remove access, remove this address from Cloudflare Access.';
      return;
    }
    const cancel=()=>change('revoke');
    if (['Queued','Verifying','Sending','Review'].includes(status)) {
      note.textContent=({Queued:'Waiting for the next delivery check.',Verifying:'Waiting for the tester to verify their email. The 48-hour window has not started.',Sending:'Sending invitation…',Review:'Delivery uncertain. Check before resending.'})[status];
      if(status==='Review')controls.append(button('Resend invite',()=>change('resend')));
      controls.append(button('Cancel invite',cancel));
      return;
    }
    if(status==='Not issued'||status==='Revoked') controls.append(button('Send invite',()=>change('send')));
    if(status==='Expired'||status==='Pending')controls.append(button('Resend invite',()=>change('resend')));
    if(status==='Pending'){
      if(['Delivered','Accepted'].includes(row.delivery))note.textContent='Email · '+row.delivery;
      controls.append(button('Cancel invite',cancel));
    }
    if (status!=='Pending') {
      const manual=el('details');
      manual.append(el('summary','Manual delivery'),el('p','Only use this if site access is already set up.'),button('Generate invitation',()=>change('generate')));
      controls.append(manual);
      return;
    }
    if (/^v2_[0-9a-f]{64}$/.test(token)) {
      const link=location.origin+'/beta-invite.html#invite='+token;
      const subject='Your Amuslate Round 1 invitation';
      const first=address.split('@')[0].split(/[.+_-]/)[0];
      const name=field(controls,'First name for email','input',first.charAt(0).toUpperCase()+first.slice(1));
      name.maxLength=60;
      const message=()=>[
        'Hi '+(name.value.trim() || tester.label)+',',
        'Thanks for helping me test Amuslate! Your single-use invitation expires 48 hours after generation ('+date.toUTCString()+').',
        'First open '+location.origin+'/ and request a Cloudflare Access PIN using '+address+'. Enter the PIN and keep that browser open.',
        'Then open this private link in the same browser and profile, choose a password of at least eight characters and select Accept invitation:',
        link,
        'Sign in under My account and open your Round 1 checklist for five short tasks and a rating. Please keep your link and PIN private. If you need help, reply to this email.',
        'Thanks!\r\nThe Amuslate team'
      ].join('\r\n\r\n');
      const valid=()=>{
        if (date.getTime()>Date.now()) return true;
        note.textContent='Invitation expired. Refresh to update the status.';
        return false;
      };
      async function copy(value) {
        if (!valid()) return;
        try {
          await navigator.clipboard.writeText(value);
          note.textContent='Copied. Share only with '+address+'.';
        } catch {
          const fallback=el('textarea');
          fallback.readOnly=true;
          fallback.value=value;
          note.replaceChildren('Clipboard unavailable. Copy the selected text manually.',fallback);
          fallback.select();
        }
      }
      const compose=el('a','Open email app','button');
      function personalize() {
        compose.href='mailto:'+encodeURIComponent(address).replace('%40','@')+
          '?subject='+encodeURIComponent(subject)+'&body='+encodeURIComponent(message());
      }
      name.oninput=personalize;
      personalize();
      compose.onclick=valid;
      controls.append(button('Copy activation link',()=>copy(link)),
        button('Copy invitation email',()=>copy('Subject: '+subject+'\r\n\r\n'+message())),compose);
      note.textContent='Copy or open the email before leaving this tab. Refreshing clears the private link.';
    } else {
      note.textContent='Regenerate to get a new link. The previous link will stop working.';
    }
    controls.append(button('Regenerate invitation',()=>change('regenerate')));
  }
  return display;
}

export function betaPortal(client, run, accepted, safe) {
  let alive = true, modal, pending = false, loadingChecklist;
  const panel = id('beta-admin');
  const nav = document.querySelector('.admin-nav');
  const identity = id('beta-identity');
  const checklist = el('div');
  identity.parentElement.after(checklist);
  let view = 'Questions';
  function reset() {
    alive = false;
    checklist.remove();
    modal?.close();
    panel.replaceChildren();
    panel.hidden = nav.hidden = true;
    nav.onclick = null;
    identity.textContent = '';
  }
  async function ask(activity,game=null) {
    if (!alive || modal || pending || !safe()) return;
    pending = true;
    try {
      const result = await client.nextQuestion(activity,game);
      await loadingChecklist;
      if (!alive || !safe() || result.status!=='accepted' || !result.data) return;
      modal = presentQuestion(result.data, async payload => {
        const receipt = await client.answerQuestion(payload);
        if (receipt.status!=='accepted' || receipt.data!==payload.p_token) throw Error();
      },()=>{modal=null;},()=>checklist.suggest?.(activity,game));
    } finally { pending=false; }
  }
  async function refresh(params={}) {
    const result = await client.feedbackDashboard(params);
    if (!alive) return;
    if (result.status!=='accepted') {
      panel.replaceChildren();
      panel.hidden = true;
      accepted(result);
      return;
    }
    const data = result.data;
    panel.hidden = false;
    const tabs = el('div',null,'beta-tabs');
    const body = el('div');
    const questions = data.questions ?? [];
    const history = new Map(questions.map(q=>[q.id+'/'+q.revision,q]));
    const submitted = data.responses.filter(r=>r.decision==='submit');
    const reports = [...submitted,...data.voluntary];
    const summary = el('div',null,'beta-counts');
    for (const [value,label] of [[submitted.length,'Answers'],[data.voluntary.length,'Reports'],[reports.filter(r=>!r.reviewed).length,'To review']]) {
      const stat = el('div');
      stat.append(el('strong',value),label);
      summary.append(stat);
    }
    panel.replaceChildren(button('Close administration',()=>{
      panel.hidden=true;
      panel.replaceChildren();
      nav.focus();
    }),el('h2','Beta administration'),summary,tabs,body);
    const exportCsv = () => run(async ()=>{
      const csv = accepted(await client.exportFeedback());
      const link = el('a');
      link.href = URL.createObjectURL(new Blob([csv],{type:'text/csv;charset=utf-8'}));
      link.download = 'amuslate-feedback.csv';
      link.click();
      setTimeout(()=>URL.revokeObjectURL(link.href),1000);
    });
    function render() {
      body.replaceChildren();
      tabs.replaceChildren();
      for (const name of ['Questions','Results','Inbox','Password resets','Testers','Round 1','Prompt history','Frequency']) {
        const tab = button(name,()=>{view=name;render();});
        tab.setAttribute('aria-pressed',String(name===view));
        tabs.append(tab);
      }
      tabs.append(button('Refresh',()=>run(()=>refresh())));
      if (view==='Round 1') return void ownerProgress(body,client);
      if (view==='Password resets') {
        const list=el('div','Loading requests…');
        body.append(list);
        async function load(close=null) {
          try {
            const rows=accepted(await client.resetInbox(close));
            if (!alive || !list.isConnected) return;
            list.textContent=rows.length?'Automatic delivery is pending or unavailable. Refresh after a minute. If the request remains, check recipient verification or use Generate-Invites.cmd and choose R1 through R4. Send only to the registered address, then close the request.':'No pending password resets. Requests clear automatically when the email service accepts them.';
            for (const row of rows) {
              const card=el('article');
              card.append(el('strong',row.label),el('p',row.address),el('small',new Date(row.requested).toLocaleString()),
                button('Close request',()=>run(()=>load(row.id))));
              list.append(card);
            }
          } catch { list.textContent='Could not confirm requests. Select Refresh to retry.'; }
        }
        return void load();
      }
      if (view==='Prompt history') {
        const rows=data.responses.filter(r=>r.decision==='skip'||r.decision==='later')
          .sort((a,b)=>Date.parse(b.responded)-Date.parse(a.responded));
        const skipped=rows.filter(r=>r.decision==='skip').length;
        body.append(el('p',skipped+' skipped · '+(rows.length-skipped)+' deferred'));
        for (const row of rows) {
          const card=el('article');
          card.append(el('strong',row.label+' · '+(row.decision==='skip'?'Skipped':'Not Now')),
            el('p',history.get(row.id+'/'+row.revision)?.prompt ?? 'Question '+row.id),
            el('small',[row.game,new Date(row.responded).toLocaleString()].filter(Boolean).join(' · ')));
          body.append(card);
        }
        return;
      }
      tabs.append(button('Export CSV',exportCsv));
      if (view==='Frequency') {
        const form = el('form',null,'beta-editor');
        const daily = field(form,'Daily limit per tester (UTC)','input',data.limits.daily);
        const interval = field(form,'Minutes between automatic prompts','input',data.limits.minutes);
        for (const [input,min,max] of [[daily,-1,25],[interval,0,10080]]) Object.assign(input,{type:'number',min,max,required:true});
        form.append(el('p','Daily limit −1 allows unlimited prompts. Zero pauses prompts. Set minutes to 0 for no wait between activities.'),el('button','Save frequency','primary'));
        form.onsubmit = e => {e.preventDefault();run(()=>refresh({p_daily:+daily.value,p_minutes:+interval.value}));};
        body.append(form);
      } else if (view==='Testers') {
        if (oneLink) {
          const result=el('p');
          result.setAttribute('role','status');
          body.append(el('h3','Round 1 invitations'),
            el('p','Reserve the tester’s email and approve it in Cloudflare Access. Then send the same beta link to every tester.'),
            button('Copy beta link',async()=>{
              try {await navigator.clipboard.writeText(betaLink);result.textContent='Beta link copied.';}
              catch {result.textContent=betaLink;}
            }),result);
        } else body.append(el('h3','Round 1 invitations'),el('p','Send invite sets up site access and requests email verification if needed. The invitation lasts 48 hours from issue. Select Refresh for updates.'));
        const cards=[];
        const reserve = el('form',null,'beta-editor');
        const email = field(reserve,'Tester email','input');
        Object.assign(email,{type:'email',required:true,maxLength:254,autocomplete:'off'});
        reserve.append(el('p','Reserving a number does not send an invitation or grant site access.'),
          el('button','Reserve tester number','primary'));
        reserve.onsubmit = e => {
          e.preventDefault();
          run(async()=>{
            const label = accepted(await client.reserveTester(email.value.trim()));
            await refresh();
            id('online-status').textContent = label + ' is reserved. No invitation was sent.';
          });
        };

        for (const r of data.roster ?? []) {
          const card = el('article');
          card.append(el('strong',r.label),el('p',r.address));
          if (r.number>=1) cards.push(invitationControls(card,r,client,accepted));
          else card.append(el('small',r.number===-1?'AI controlled':r.account_id?'Activated':'Reserved'));
          if(r.number>0){
            const detail=el('div');
            card.append(button('View progress',()=>{
              detail.replaceChildren();
              ownerProgress(detail,{roundOneProgress:async()=>{
                const result=await client.roundOneProgress();
                return {...result,data:result.data?.filter(t=>t.label===r.label)};
              }});
            }),button('View feedback',()=>{
              const items=[...reports,...data.responses.filter(x=>['skip','later'].includes(x.decision))].filter(x=>x.label===r.label);
              detail.replaceChildren(el('h4',items.length?'Feedback and prompt history':'No feedback yet.'));
              for(const item of items){
                const heading=item.category??history.get(item.id+'/'+item.revision)?.prompt??'Feedback';
                const answer=({skip:'Skipped',later:'Not Now'})[item.decision] || [item.answer?.join(', '),item.comment].filter(Boolean).join(' · ');
                detail.append(el('strong',heading),el('p',answer),el('small',new Date(item.responded??item.submitted_at).toLocaleString()));
              }
            }),detail);
          }
          body.append(card);
        }
        body.append(reserve);
        client.round1Invitations().then(result=>{
          if (!reserve.isConnected) return;
          const state=accepted(result);
          for (const display of cards) display(state);
        }).catch(()=>{
          if (reserve.isConnected) reserve.before(el('p','Invitations unavailable. Refresh to retry.'));
        });
      } else if (view==='Inbox') {
        const review = (r,voluntary) => run(()=>refresh({[voluntary?'p_report':'p_token']:voluntary?r.id:r.token,p_reviewed:!r.reviewed}));
        if (!reports.length) body.append(el('p','No feedback yet.'));
        for (const r of reports.sort((a,b)=>Date.parse(b.responded??b.submitted_at)-Date.parse(a.responded??a.submitted_at))) {
          const voluntary = !r.token;
          const card = el('article');
          card.append(el('strong',r.label+' · '+r.address),el('p',r.category ?? history.get(r.id+'/'+r.revision)?.prompt),
            el('small',[r.game,new Date(r.responded??r.submitted_at).toLocaleString()].filter(Boolean).join(' · ')));
          if (r.answer?.length) card.append(el('b',r.answer.join(', ')));
          if (r.comment) card.append(el('p',r.comment,'beta-note'));
          if (r.follow_up) card.append(el('small','Follow-up requested'));
          card.append(button(r.reviewed?'Mark unreviewed':'Mark reviewed',()=>review(r,voluntary)));
          body.append(card);
        }
      } else {
        const mount = el('div');
        const edit = q => editor(mount,q,params=>run(async()=>{
          accepted(await client.saveQuestion(params));
          await refresh();
        }));
        if (view==='Questions') body.append(button('New question',()=>edit(null)),mount);
        const seen = new Set();
        for (const q of questions) {
          if (view==='Questions' && seen.has(q.id)) continue;
          seen.add(q.id);
          const card = el('article');
          card.append(el('small','#'+q.id+' · v'+q.revision+' · '+formats[q.kind]+' · '+(q.game || 'All games')),el('h3',q.prompt));
          if (view==='Questions') {
            card.append(el('p',(q.active?'Active':'Retired')+' · '+triggers[q.activity]),button('Edit',()=>edit(q)));
          } else {
            const rows = data.responses.filter(r=>r.id===q.id && r.revision===q.revision);
            card.append(el('p',q.responses+' answers · '+q.shown+' shown · '+rows.filter(r=>r.decision==='skip').length+' skipped · '+rows.filter(r=>r.decision==='later').length+' deferred'));
            if (q.average!=null) card.append(el('strong','Average '+q.average+' / 5'));
            for (const [option,pct] of Object.entries(q.percentages ?? {})) {
              const bar = el('meter');
              bar.max = 100;
              bar.value = pct;
              bar.setAttribute('aria-label',option);
              card.append(el('p',option+' · '+pct+'%'),bar);
            }
          }
          body.append(card);
        }
      }
    }
    render();
  }
  function owner(allowed) {
    if (!alive) return;
    if (!allowed && !checklist.hasChildNodes()) loadingChecklist=testerChecklist(checklist,client);
    checklist.hidden = allowed;
    nav.hidden = !allowed;
    if (!allowed) { panel.replaceChildren(); panel.hidden = true; return; }
    nav.href = '#beta-admin';
    nav.onclick = event => {
      event.preventDefault();
      run(async()=>{await refresh(); panel.scrollIntoView();});
    };
  }
  return {reset,ask,owner,refresh};
}
