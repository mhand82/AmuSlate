const groups = [
  ['Registration and login', [
    'Receive your invitation email','Enter the verification PIN','Accept your invitation',
    'Create a password','Sign in','Check your assigned beta name','Sign out and back in'
  ]],
  ['Website and navigation', [
    'Explore the homepage','Browse the game library','Find account settings','Find online matches',
    'Check text and buttons for readability','Check for overlapping or cut-off content',
    'Try a phone and computer if available'
  ]],
  ['Gameplay', [
    'Launch a game','Try learning the game without help','Test the controls','Finish a game',
    'Check the winner or result','Start another game','Try three different games if available'
  ]],
  ['Online multiplayer', [
    'Play the Beta Test Bot','Invite another tester','Accept an invitation',
    'Compare boards with your opponent','Check that turns alternate','Test quick replies','Finish an online match'
  ]],
  ['Saving and recovery', [
    'Refresh during an online game','Close and reopen the browser','Resume an unfinished match',
    'Sign out and return to a match','Check completed results','Resume on another device if available'
  ]],
  ['Bugs and performance', [
    'Check loading times','Check for unresponsive buttons','Check for incorrect game behavior',
    'Watch for freezes or crashes','Check for confusing instructions','Look for spelling or visual errors',
    'Send a report or general comments through Beta Feedback'
  ]],
  ['Ratings', [
    'Registration experience','Ease of navigation','Website appearance','Game enjoyment',
    'Game controls','Online multiplayer','Speed and responsiveness','Overall experience'
  ],'r'],
  ['Final questions', [
    'What was your first impression of Amuslate?','What was your favorite game?',
    'What was your least favorite game, and why?','What was the most frustrating part of testing?',
    'Was anything difficult to understand?','What feature do you wish Amuslate had?',
    'What would you change first?','Would you use Amuslate again voluntarily?',
    'Would you recommend Amuslate to someone else?','Would you like to participate in Round 2?'
  ],'q']
];
let check = 0;
const sections = groups.map(([title,labels,type='c'])=>({
  title,type,items:labels.map((label,i)=>({label,key:type+(type==='c'?++check:i+1)}))
}));
function add(parent, tag, text='') {
  const node = document.createElement(tag);
  node.textContent = text;
  parent.append(node);
  return node;
}
function render(root, answers, client) {
  root.classList.add('round-one');
  const summary = add(root,'summary');
  const meter = add(root,'progress');
  meter.max = check;
  meter.setAttribute('aria-label','Checks completed');
  const counters = [];
  function update() {
    let done=0, replies=0;
    for (const {heading,section} of counters) {
      const n = section.items.filter(({key})=>answers[key]?.trim()).length;
      heading.textContent = section.title+' · '+n+'/'+section.items.length;
      if (section.type==='c') done+=n; else replies+=n;
    }
    meter.value = done;
    summary.textContent = (client?'Round 1 checklist':'Progress')+' · '+done+'/'+check+' checks · '+replies+'/18 responses';
  }
  if (client) {
    add(root,'p','Check each task after trying it, even if something went wrong. Report problems in Beta Feedback. Leave unavailable tasks unchecked.');
    add(root,'p','The site owner can see your progress and responses. Leave out passwords, PINs and invitation links.');
  }
  for (const section of sections) {
    const group = add(root,'details');
    const heading = add(group,'summary');
    counters.push({heading,section});
    if (section.type==='r') add(group,'small','1 = poor · 5 = excellent');
    if (section.type==='q' && client) add(group,'small','Select Save answer after writing each response.');
    for (const {label,key} of section.items) {
      const value = answers[key] || '';
      const row = add(group,'div');
      if (!client) {
        if (section.type==='c') add(row,'span',(value?'✓ Done · ':'Open · ')+label);
        else { add(row,'strong',label); add(row,'p',value || 'No response'); }
        continue;
      }
      const field = add(row,'label');
      const input = add(field,section.type==='c'?'input':section.type==='r'?'select':'textarea');
      field.prepend(label);
      let save;
      if (section.type==='c') {
        input.type='checkbox';
        input.checked=!!value;
        field.prepend(input);
      } else if (section.type==='r') {
        input.add(new Option('Choose',''));
        for (let i=1;i<=5;i++) input.add(new Option(i,i));
        input.value=value;
      } else {
        input.maxLength=2000;
        input.value=value;
        save=add(row,'button','Save answer');
        save.type='button';
      }
      const status=add(row,'small');
      status.setAttribute('role','status');
      const retry=add(row,'button','Retry save');
      retry.type='button';
      retry.hidden=true;
      async function persist() {
        const next=section.type==='c'?(input.checked?'done':''):input.value.trim();
        input.disabled=retry.hidden=true;
        if (save) save.disabled=true;
        status.textContent='Saving…';
        try {
          const result=await client.roundOne({p_item:key,p_value:next});
          if (result.status!=='accepted' || result.data?.[key]!==next) throw Error();
          answers[key]=next;
          update();
          status.textContent='Saved';
        } catch {
          status.textContent='Save unconfirmed. Retry before leaving.';
          retry.hidden=false;
        } finally {
          input.disabled=false;
          if (save) save.disabled=false;
        }
      }
      retry.onclick=persist;
      if (save) {
        save.onclick=persist;
        input.oninput=()=>{ status.textContent='Unsaved changes'; };
      } else input.onchange=persist;
    }
  }
  update();
}

export async function testerChecklist(root,client) {
  root.textContent='Loading Round 1 checklist…';
  try {
    const result=await client.roundOne({});
    if (result.status!=='accepted' || !result.data) throw Error();
    root.replaceChildren();
    render(add(root,'details'),result.data,client);
  } catch {
    root.textContent='Checklist unavailable. ';
    const retry=add(root,'button','Reload checklist');
    retry.type='button';
    retry.onclick=()=>testerChecklist(root,client);
  }
}

export async function ownerProgress(body,client) {
  const mount=add(body,'div','Loading tester progress…');
  try {
    const result=await client.roundOneProgress();
    if (result.status!=='accepted' || !Array.isArray(result.data)) throw Error();
    mount.textContent=result.data.length?'Select Refresh for the latest saved progress.':'No testers reserved yet.';
    for (const tester of result.data) {
      const card=add(mount,'article');
      add(card,'h3',tester.label);
      add(card,'small',tester.updated?'Last saved '+new Date(tester.updated).toLocaleString():
        tester.active?'Not started':'Awaiting activation');
      render(add(card,'details'),tester.answers);
    }
  } catch { mount.textContent='Could not load progress. Select Refresh to retry.'; }
}
