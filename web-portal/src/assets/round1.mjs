// Stable answer keys keep each assignment aligned with the original Round 1 records.
const assignments = [
  ['Getting around', [
    ['c6','Check your assigned beta name in My account.'],
    ['c8','Explore the homepage. Can you tell where to start?'],
    ['c9','Find the game library and browse the games.'],
    ['c12','Check whether the text and buttons are easy to read.'],
    ['c7','Sign out, sign back in and return to this checklist.']
  ], ['r2','Ease of navigation'], ['q1','What was your first impression of Amuslate?']],
  ['Playing a game', [
    ['c15','Launch a short game from the library.'],
    ['c16','Try to learn the game from the instructions on screen.'],
    ['c17','Try the controls. Does each tap or click do what you expect?'],
    ['c18','Finish a game and check the result.'],
    ['c20','Start another game and check that the board resets.']
  ], ['r4','Game enjoyment'], ['q5','Was anything difficult to understand?']],
  ['Online play', [
    ['c11','Find Online matches.'],
    ['c23','Invite another tester to Connect Four. If nobody is ready, play the Beta Test Bot instead.'],
    ['c26','Make a move and check that turns alternate.'],
    ['c25','Compare boards with your partner. With the bot, check that both moves appear.'],
    ['c28','Finish the match and check the result.']
  ], ['r6','Online multiplayer'], ['q4','What, if anything, felt frustrating?']],
  ['Returning to a match', [
    ['c24','Accept a Connect Four invitation if available. Otherwise play the Beta Test Bot.'],
    ['c29','After a few turns, remember your pieces and refresh the page.'],
    ['c31','Reopen the match and check that your pieces are still there.'],
    ['c32','Sign out and back in. Find the same match again.'],
    ['c33','Finish the match and check that the result stays saved.']
  ], ['r7','Speed and responsiveness'], ['q7','What would you change first?']]
];

export function assignmentFor(label) {
  const number = Number(/^Beta User ([1-9][0-9]*)$/.exec(label)?.[1]);
  if (!Number.isSafeInteger(number)) throw Error('Unknown tester');
  const [title,tasks,rating,question] = assignments[(number-1)%assignments.length];
  const item = ([key,label])=>({key,label});
  return [
    {title,type:'c',items:tasks.map(item)},
    {title:'Your rating',type:'r',items:[item(rating)]},
    {title:'Optional comment',type:'q',items:[item(question)]}
  ];
}

function add(parent, tag, text='') {
  const node = document.createElement(tag);
  node.textContent = text;
  parent.append(node);
  return node;
}
function render(root, answers, label, client) {
  const sections = assignmentFor(label);
  const check = sections[0].items.length;
  root.classList.add('round-one');
  const summary = add(root,'summary');
  const meter = add(root,'progress');
  meter.max = check;
  meter.setAttribute('aria-label','Checks completed');
  const counters = [];
  const tasks = new Map();
  function update() {
    let done=0, rated=false;
    for (const {heading,section} of counters) {
      const n = section.items.filter(({key})=>answers[key]?.trim()).length;
      heading.textContent = section.title + (section.type==='c'?' · '+n+'/'+section.items.length:n?' · Saved':'');
      if (section.type==='c') done+=n; else if (section.type==='r') rated=!!n;
    }
    meter.value = done;
    summary.textContent = (client?'Round 1 checklist':'Progress')+' · '+done+'/'+check+' tasks · '+(rated?'Rating saved':'Rating pending')+(rated && done===check?' · Complete':'');
  }
  if (client) {
    add(root,'p','Try five tasks and give one rating. Tick a box here or choose Mark done in a prompt. Wait for Saved before leaving. Use Beta Feedback for problems.');
    add(root,'p','The site owner can see your progress and responses. Leave out passwords, PINs and invitation links.');
  }
  for (const section of sections) {
    const group = add(root,'details');
    const heading = add(group,'summary');
    group.open = section.type!=='q';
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
          return true;
        } catch {
          status.textContent='Save unconfirmed. Retry before leaving.';
          retry.hidden=false;
        } finally {
          input.disabled=false;
          if (save) save.disabled=false;
        }
      }
      retry.onclick=persist;
      if (section.type==='c') tasks.set(key,{key,label,input,persist});
      if (save) {
        save.onclick=persist;
        input.oninput=()=>{ status.textContent='Unsaved changes'; };
      } else input.onchange=persist;
    }
  }
  update();
  if (client) return (activity,game)=>{
    const preferred = {
      account:['c6','c11'], welcome:['c6','c11'], return_visit:['c7','c32'],
      browse:['c9','c12'], invite:['c23','c24'], resume:['c31','c26','c25'],
      after_game:game==='connect_four'?['c28','c33']:['c18','c15','c17']
    }[activity] ?? [];
    const open = [...tasks.values()].filter(t=>!answers[t.key] && !t.input.disabled);
    const item = preferred.map(k=>open.find(t=>t.key===k)).find(Boolean) ?? open[0];
    if (!item) return null;
    return {label:item.label, async mark(){
      item.input.checked=true;
        if (!await item.persist()) throw Error('Save unconfirmed');
    }};
  };
}

export async function testerChecklist(root,client) {
  root.textContent='Loading Round 1 checklist…';
  try {
    const result=await client.roundOne({});
    if (result.status!=='accepted' || !result.data) throw Error();
    root.replaceChildren();
    root.suggest=render(add(root,'details'),result.data,document.getElementById('beta-identity').textContent.trim(),client);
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
      add(card,'strong',assignmentFor(tester.label)[0].title);
      render(add(card,'details'),tester.answers,tester.label);
    }
  } catch { mount.textContent='Could not load progress. Select Refresh to retry.'; }
}
