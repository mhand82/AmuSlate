const SUITS = ['S','H','C','D'];
const RANKS = ['2','3','4','5','6','7','8','9','10','J','Q','K','A'];
const SUIT_NAMES = {S:'spades', H:'hearts', C:'clubs', D:'diamonds'};
const DIR = ['S','W','N','E'];
const cfg = {ai:'INTERMEDIATE', target:IS_HEARTS ? 50 : 250};
const el = id => document.getElementById(id);
let settings, names, hands, scores, bags, bids, tricksWon, penalties, jackSeat;
let handNumber, turn, trick, broken, peekHide, bidding, finished, settleTimer, focusNextCard;

function selectOpt(btn,key,value) {
  btn.parentElement.querySelectorAll('[onclick^="selectOpt"]').forEach(b=>b.classList.toggle('selected', b===btn));
  cfg[key] = value;
}
function startMatch() {
  clearTimeout(settleTimer);
  settings = {...cfg, jack:el('jd-opt')?.classList.contains('selected'), nil:el('nil-opt')?.classList.contains('selected')};
  names = [(el('p1-name-input').value || 'South').toUpperCase(),'WEST','NORTH','EAST'];
  scores = IS_HEARTS ? [0,0,0,0] : [0,0];
  bags = [0,0];
  handNumber = 0;
  peekHide = finished = focusNextCard = false;
  logEntries = [];
  dealHand();
}
function dealHand() {
  const deck = SUITS.flatMap(s => RANKS.map((r,i) => ({s,r,v:i+2})));
  for (let i=deck.length-1; i>0; i--) {
    const j=Math.floor(Math.random()*(i+1));
    [deck[i],deck[j]]=[deck[j],deck[i]];
  }
  hands = [[],[],[],[]];
  deck.forEach((card,i) => hands[i%4].push(card));
  hands.forEach(hand => hand.sort((a,b) => a.s.localeCompare(b.s) || a.v-b.v));
  trick = [];
  broken = false;
  tricksWon = [0,0,0,0];
  penalties = [0,0,0,0];
  jackSeat = -1;
  turn = IS_HEARTS ? hands.findIndex(hand=>hand.some(c=>c.s==='C' && c.v===2)) : handNumber%4;
  handNumber++;
  bidding = !IS_HEARTS;
  if (bidding) {
    bids = hands.map(hand=>{
      const likely=hand.filter(c=>c.v===14 || (c.s==='S' && c.v>=10)).length;
      if (settings.nil && settings.ai!=='BEGINNER' && !likely && hand.every(c=>c.v<13) &&
          hand.filter(c=>c.s==='S').length<=2) return 0;
      return Math.max(1,likely);
    });
    const select = el('south-bid');
    select.replaceChildren();
    for (let i=settings.nil?0:1; i<=13; i++) select.add(new Option(i ? String(i) : '0 · Nil',String(i)));
    select.value = String(bids[0]);
  }
  addLog('Hand '+handNumber+' dealt.');
  advance();
}
function submitBid() {
  if (!bidding || finished) return;
  const bid = Number(el('south-bid').value);
  if (!Number.isInteger(bid) || bid < (settings.nil?0:1) || bid>13) return;
  bids[0] = bid;
  bidding = false;
  addLog('Bids S/W/N/E: '+bids.join('/'));
  advance();
}
function penalty(c) { return c.s==='H' ? 1 : Number(c.s==='S' && c.v===12)*13; }
function legalCards(seat) {
  const hand=hands[seat];
  const first=tricksWon.every(n=>n===0);
  if (!trick.length && first && IS_HEARTS) return hand.filter(c=>c.s==='C' && c.v===2);
  const suit=trick[0]?.card.s;
  if (suit && hand.some(c=>c.s===suit)) return hand.filter(c=>c.s===suit);
  const restricted=IS_HEARTS?'H':'S';
  const allowed=hand.filter(c=>(suit || broken || c.s!==restricted) && (!IS_HEARTS || !first || !penalty(c)));
  return allowed.length ? allowed : hand;
}
function strength(c,lead) {
  if (!IS_HEARTS && c.s==='S') return c.v+16;
  return c.s===lead ? c.v : 0;
}
function winner(cards) {
  const lead=cards[0].card.s;
  return cards.reduce((best,entry)=>strength(entry.card,lead)>strength(best.card,lead)?entry:best);
}
function aiPick(seat) {
  const legal=legalCards(seat).slice().sort((a,b)=>a.v-b.v);
  if (settings.ai==='BEGINNER') return legal[Math.floor(Math.random()*legal.length)];
  if (!trick.length || settings.ai==='INTERMEDIATE') return legal[0];
  const best=winner(trick), lead=trick[0].card.s;
  const losing=legal.filter(c=>strength(c,lead)<=strength(best.card,lead));
  if (IS_HEARTS) return losing.sort((a,b)=>penalty(a)-penalty(b) || a.v-b.v).at(-1) || legal[0];
  if (!bids[seat]) return losing.at(-1) || legal[0];
  if (best.seat%2===seat%2) return legal[0];
  return legal.find(c=>strength(c,lead)>strength(best.card,lead)) || legal[0];
}
function put(seat,card) {
  hands[seat].splice(hands[seat].indexOf(card),1);
  trick.push({seat,card});
  if (card.s===(IS_HEARTS?'H':'S')) broken=true;
  turn=(seat+1)%4;
}
function playSouth(index) {
  const card=hands[0][index];
  if (finished || bidding || peekHide || turn!==0 || trick.length===4 || !legalCards(0).includes(card)) return;
  triggerHaptic(14);
  put(0,card);
  advance();
}
function advance() {
  if (!bidding) {
    while (trick.length<4 && turn!==0) put(turn,aiPick(turn));
  }
  render();
  if (trick.length===4) settleTimer=setTimeout(resolveTrick,650);
}
function resolveTrick() {
  if (finished || trick.length!==4) return;
  const seat=winner(trick).seat;
  tricksWon[seat]++;
  if (IS_HEARTS) {
    penalties[seat]+=trick.reduce((sum,entry)=>sum+penalty(entry.card),0);
    if (trick.some(e=>e.card.s==='D' && e.card.v===11)) jackSeat=seat;
  }
  addLog(names[seat]+' won trick '+tricksWon.reduce((a,b)=>a+b)+'.');
  turn=seat;
  trick=[];
  if (hands.every(h=>!h.length)) finishHand();
  else advance();
}
function finishHand() {
  if (IS_HEARTS) {
    const moon=penalties.indexOf(26);
    scores=scores.map((n,i)=>n+(moon<0?penalties[i]:i===moon?0:26)-(settings.jack && jackSeat===i?10:0));
    if (moon>=0) addLog(names[moon]+' shot the moon.');
  } else {
    for (let team=0; team<2; team++) {
      const contract=bids[team]+bids[team+2];
      const over=tricksWon[team]+tricksWon[team+2]-contract;
      scores[team]+=over<0 ? -10*contract : 10*contract+over;
      bags[team]+=Math.max(over,0);
      scores[team]-=100*Math.floor(bags[team]/10);
      bags[team]%=10;
      for (const seat of [team,team+2]) {
        if (settings.nil && bids[seat]===0) scores[team]+=tricksWon[seat]===0?100:-100;
      }
    }
  }
  if (Math.max(...scores)<settings.target) return dealHand();
  finished=true;
  const best=(IS_HEARTS?Math.min:Math.max)(...scores);
  const labels=IS_HEARTS?names:['SOUTH & NORTH','WEST & EAST'];
  const winners=labels.filter((_,i)=>scores[i]===best);
  el('gameover-summary').textContent=(winners.length===1?winners[0]+' wins':'Tie: '+winners.join(' and '))+' · '+scores.join(' / ');
  render();
  triggerHaptic(52);
  openModal('modal-gameover');
  el('modal-gameover').querySelector('button').focus();
}
function togglePeek() { peekHide=!peekHide; render(); }
function cardNode(card,index) {
  const button=index!==undefined;
  const node=document.createElement(button?'button':'span');
  node.className='std-card';
  node.setAttribute('aria-label',card.r+' of '+SUIT_NAMES[card.s]);
  node.innerHTML='<strong>'+card.r+'</strong>'+renderSuitSVG(card.s,18);
  if (button) {
    node.disabled=finished || bidding || trick.length===4 || turn!==0 || !legalCards(0).includes(card);
    node.onclick=()=>{
      focusNextCard=node.matches(':focus-visible');
      playSouth(index);
    };
  }
  return node;
}
function render() {
  el('north-info').textContent='NORTH (AI) · '+hands[2].length+' cards';
  el('west-seat').textContent='WEST (AI) · '+hands[1].length+' cards';
  el('east-seat').textContent='EAST (AI) · '+hands[3].length+' cards';
  for (const [seat,dir] of DIR.entries()) {
    const played=trick.find(e=>e.seat===seat);
    const slot=el('slot-'+dir);
    slot.replaceChildren(played ? cardNode(played.card) : dir);
  }
  el('score-strip').textContent=IS_HEARTS ? names.map((name,i)=>name+' '+scores[i]).join(' · ') :
    'S&N '+scores[0]+' / W&E '+scores[1]+' · Bags '+bags.join('/')+(bidding?'':' · Bids '+bids.join('/'));
  el('trump-status').textContent=(IS_HEARTS?'Hearts':'Spades')+(broken?' broken':' unbroken');
  if (!IS_HEARTS) el('bid-controls').hidden=!bidding;
  el('south-prompt').textContent=finished?'Match complete':bidding?'Bid the number of tricks you expect to take.':
    trick.length===4 ? names[winner(trick).seat]+' takes the trick.' : names[turn]+' to play · trick '+(1+tricksWon.reduce((a,b)=>a+b));
  const hand=el('south-hand');
  if (peekHide) hand.textContent='Hand hidden';
  else hand.replaceChildren(...hands[0].map(cardNode));
  const next = hand.querySelector('button:enabled');
  if (focusNextCard && next) {
    if (document.activeElement===document.body && !document.querySelector('.modal-backdrop.active')) next.focus();
    focusNextCard=false;
  }
}
startMatch();
