// Explicit per-game model adapters. Keep native game variables in their lexical
// scope. IndexedDB structured cloning preserves Sets and shared card references.
const games = {
  connect_four_v1: ['c4N c4Rows c4Cols c4Grid c4Turn c4Mode c4Hist c4WinCells setupMode setupN','renderC4','c4Mode','c4Turn===1','aiC4'],
  chess_game: ['board turn sel legal flipped history moves mode sub rights setupMode setupTier endReason','render','mode',"turn==='w'",'aiTurn'],
  checkers_v1: ['cb cturn csel cmoves cmode csub flipped chist clog setupMode setupDifficulty jumping','render','cmode',"cturn==='d'",'()=>applyChkMove(chooseLightMove())'],
  dots_and_boxes_v1: ['dabN dabMode dabAi hEdges vEdges boxes dabTurn dabHist','renderDab','dabMode','dabTurn===1','aiDab'],
  gomoku_v1: ['gmSz gmMode gmAi gmRule gmb gmTurn gmHist gmWin','renderGom','gmMode',"gmTurn==='b'",'aiGom'],
  go_v01: ['gSize gMode gb gTurn gCap gPasses gLog tutStep setupSize setupMode previousBoard finished','renderGo',"gMode==='tut'?'ai':gMode","gTurn==='b'",'aiGo'],
  othello_v1: ['ob oturn omode osub othFlip ohist olog setupMode setupTier','renderOth','omode',"oturn==='b'",'playWhite'],
  tictactoe_v1: ['tMode tVar tSz tb tTurn tHist tWin series setupMode setupVariant result','renderTtt','tMode',"tTurn==='X'",'aiTtt'],
  backgammon_v1: ['pts bar off bgTurn dice bgSel bgMode bgAi bgLog setupMode setupAi','renderBg','bgMode',"bgTurn==='d'",'()=>dice.length?aiBgTurn():rollBgDice(aiBgTurn)'],
  blackjack_v1: ['cfg shoe dealer player bank bet inRound pName'],
  dominoes_v1: ['variant players boneyard chain scores turn selected passes hidden handoff finished','render',null,null,'aiMove'],
  liars_dice_v1: ['players turn curBid bQty bFace hideCup cfg covered finished','render',null,null,'()=>beginTurn(false)'],
  mahjong_match_v1: ['tiles selId history hintPair cfg'],
  mahjong_v01: ['wall hand river melds selIdx hideHand pName'],
  parcheesi_v1: ['players turn dice mode nameSouth finished','render',null,null,'()=>rollParcheesi(true)'],
  phase10_v1: ['cfg deck discard players turn hasDrawn selIdx','render',null,null,'resumeDiscard'],
  rummikub_v1: ['pool tableMelds players turn selected cfg','render',null,null,'resumeDiscard'],
  scrabble_v1: ['bag board rack pending selRack scores pName cfg'],
  snakes_and_ladders_v1: ['players turn finished','render',null,null,'()=>rollSnl(true)'],
  texas_holdem_v1: ['cfg deck players comm pot currentBet raiseTo street turn hideCards dealer minRaise','render',null,null,'()=>takeAction(chooseAiAction())'],
  uno_v1: ['cfg deck discard players turn dir activeColor drewThisTurn unoCalled handHidden pendingWildCard activeMode stacking drawUntilPlayable pendingDraw drawnCard finished','renderAll',null,null,'runAiTurn'],
  yahtzee_v1: ['dice held rollsLeft sheet yahtzeeBonus pName mode aiSheet aiBonus'],
  sudoku: ['solution board given notes undoStack sel notesMode showRemaining errors elapsed finished','renderAll'],
  crosswords_v1: ['puzzle cellMap activeEntry activeIdx drawerOpen hintsUsed solved','renderAll'],
  solitaire_v1: ['dealDraw stock waste foundations tableau selected history logs moves','renderAll'],
  word_solitaire_v1: ['stock waste slots tableau catTotals totalWords movesLeft selected history logs finished','renderAll'],
  wordle_v1: ['target guesses current gameOver hintsLeft keyStates streak played','renderBoard'],
};
games.hearts_v1=games.spades_v1=['settings names hands scores bags bids tricksWon penalties jackSeat handNumber turn trick broken peekHide bidding finished','render'];

export function checkpoints(html,path,relative) {
  const slug=path.split('/').pop().replace('.html','');
  const [fields,paint='render',mode,human,bot]=games[slug];
  const trick=['hearts_v1','spades_v1'].includes(slug);
  const cfg=trick||slug==='sudoku'||path.includes('casual-daily-puzzles/');
  const names=(fields+(path.includes('card-tile-dice/')?' logEntries':'')).split(' ').join(',');
  const cpu=mode?"("+mode+")==='ai' && !("+human+")":bot?'!!players[turn]?.isAi':'false';
  const turn=mode?`(${mode})==='ai'?(${human}?'Your turn':'AI turn'):(${human}?'Player 1':'Player 2')`:bot?"players[turn]?.isAi?'AI turn':players.filter(p=>!p.isAi).length===1?'Your turn':'Player '+(turn+1)":'""';
  let extra='';
  if(bot==='resumeDiscard'){
    const callback=html.match(/setTimeout\(\(\)=>\{([\s\S]*?)\},4[05]0\);/);
    if(!callback)throw Error(path);
    extra='function resumeDiscard(){'+callback[1]+'}';
  }
  const timer=slug==='backgammon_v1'?'turnTimer':bot==='resumeDiscard'?'discardTimer':'aiTimer';
  const restore=bot?`clearTimeout(${timer});if(!ended && ${cpu}) ${timer}=setTimeout(${bot},350);`:trick?'clearTimeout(settleTimer);if(!ended && trick.length===4)settleTimer=setTimeout(resolveTrick,500);':'';
  return html.replace('</body>',`<script>
  (()=>{
    let discardTimer;
    ${extra}
    const draw=${paint};
    let save=()=>{};
    ${paint}=function(...args){const value=draw(...args);save();return value};
    if(location.protocol==='file:'){
      document.addEventListener('DOMContentLoaded',()=>{document.getElementById('save-label').textContent='Not saved'});
      return;
    }
    const previousFocus=document.activeElement;
    document.body.inert=true;
    document.addEventListener('DOMContentLoaded',()=>import('${relative}resume.mjs').then(({attach})=>attach({
      slug:'${slug}', watch:fn=>save=fn,
      turn:()=>${turn},
      read:()=>({${names}${cfg?',cfg':''}}),
      restore:(s,ended)=>{
        ({${names}}=s);
        ${cfg?'Object.assign(cfg,s.cfg);':''}
        draw();
        ${slug==='wordle_v1'?'renderKeyboard();':''}
        ${restore}
      }
    })).then(()=>{
      if(previousFocus?.closest('.modal-backdrop:is(.open,.active)'))previousFocus.focus({preventScroll:true});
    }).catch(()=>{document.body.inert=false;document.getElementById('save-label').textContent='Not saved';}));
  })();
  </script></body>`);
}
