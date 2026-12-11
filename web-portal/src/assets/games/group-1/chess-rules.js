const AmuslateChessRules = (() => {
  function isOwn(p, side) { return p && (side==='w' ? p===p.toUpperCase() : p===p.toLowerCase()); }
  function isOpp(p, side) { return p && !isOwn(p, side); }
  function pseudoMoves(b, r, c) {
    const p = b[r][c]; if (!p) return [];
    const side = p === p.toUpperCase() ? 'w' : 'b';
    const t = p.toLowerCase(), res = [];
    const add = (nr, nc) => { if (nr>=0&&nr<8&&nc>=0&&nc<8&&!isOwn(b[nr][nc],side)) res.push([nr,nc]); };
    const slide = dirs => dirs.forEach(([dr,dc]) => {
      let nr=r+dr, nc=c+dc;
      while(nr>=0&&nr<8&&nc>=0&&nc<8){
        if(!b[nr][nc]) res.push([nr,nc]);
        else { if(isOpp(b[nr][nc],side)) res.push([nr,nc]); break; }
        nr+=dr; nc+=dc;
      }
    });
    if (t==='p') {
      const dir = side==='w' ? -1 : 1, start = side==='w' ? 6 : 1;
      if (r+dir>=0&&r+dir<8&&!b[r+dir][c]) {
        res.push([r+dir,c]);
        if (r===start && !b[r+2*dir][c]) res.push([r+2*dir,c]);
      }
      [-1,1].forEach(dc => {
        if (r+dir>=0&&r+dir<8&&c+dc>=0&&c+dc<8&&isOpp(b[r+dir][c+dc],side)) res.push([r+dir,c+dc]);
      });
    } else if (t==='n') {
      [[-2,-1],[-2,1],[-1,-2],[-1,2],[1,-2],[1,2],[2,-1],[2,1]].forEach(([dr,dc])=>add(r+dr,c+dc));
    } else if (t==='k') {
      for(let dr=-1;dr<=1;dr++) for(let dc=-1;dc<=1;dc++) if(dr||dc) add(r+dr,c+dc);
    } else if (t==='r') slide([[1,0],[-1,0],[0,1],[0,-1]]);
    else if (t==='b') slide([[1,1],[1,-1],[-1,1],[-1,-1]]);
    else if (t==='q') slide([[1,0],[-1,0],[0,1],[0,-1],[1,1],[1,-1],[-1,1],[-1,-1]]);
    return res;
  }
  function cloneB(b) { return b.map(row => row.slice()); }
  function inCheck(b, side) {
    let kr=-1, kc=-1; const target = side==='w'?'K':'k';
    for(let r=0;r<8;r++) for(let c=0;c<8;c++) if(b[r][c]===target){kr=r;kc=c;}
    const opp = side==='w'?'b':'w';
    for(let r=0;r<8;r++) for(let c=0;c<8;c++) if(isOwn(b[r][c],opp)) {
      if (pseudoMoves(b,r,c).some(([mr,mc])=>mr===kr&&mc===kc)) return true;
    }
    return false;
  }
  function positionAfter(b, state, move) {
    const {fr,fc,tr,tc} = move;
    const next = cloneB(b);
    const piece = b[fr][fc];
    let captured = b[tr][tc], castle = state.castle;
    const pawn = piece.toLowerCase() === 'p', king = piece.toLowerCase() === 'k';
    if (pawn && fc !== tc && !captured) {
      captured = next[fr][tc];
      next[fr][tc] = '';
    }
    next[fr][fc] = '';
    next[tr][tc] = pawn && (tr===0 || tr===7) ? (piece==='P'?'Q':'q') : piece;
    if (king) {
      castle = castle.replace(piece==='K' ? /[KQ]/g : /[kq]/g, '');
      if (Math.abs(tc-fc)===2) {
        const rookCol = tc>fc ? 7 : 0;
        next[fr][(fc+tc)/2] = next[fr][rookCol];
        next[fr][rookCol] = '';
      }
    }
    for (const [row,col,flag] of [[7,0,'Q'],[7,7,'K'],[0,0,'q'],[0,7,'k']]) {
      if ((fr===row && fc===col) || (tr===row && tc===col)) castle=castle.replace(flag,'');
    }
    const ep = pawn && Math.abs(fr-tr)===2 ? ((fr+tr)/2)*8+fc : -1;
    return { board:next, rights:{castle,ep}, captured };
  }
  function legalMoves(b, r, c, state) {
    const p = b[r][c]; if (!p) return [];
    const side = p===p.toUpperCase()?'w':'b';
    const candidates = pseudoMoves(b,r,c);
    if (p.toLowerCase()==='p' && state.ep>=0) {
      const tr=Math.floor(state.ep/8), tc=state.ep%8;
      if (tr===r+(side==='w'?-1:1) && Math.abs(tc-c)===1 && !b[tr][tc] && b[r][tc]===(side==='w'?'p':'P')) {
        candidates.push([tr,tc]);
      }
    }
    if (p.toLowerCase()==='k' && c===4 && r===(side==='w'?7:0) && !inCheck(b,side)) {
      for (const [flag,rookCol,middle,end] of [['K',7,5,6],['Q',0,3,2]]) {
        if (!state.castle.includes(side==='w'?flag:flag.toLowerCase()) || b[r][rookCol] !== (side==='w'?'R':'r')) continue;
        const clear = b[r].slice(Math.min(c,rookCol)+1,Math.max(c,rookCol)).every(square=>!square);
        if (!clear) continue;
        const transit = cloneB(b);
        transit[r][c]=''; transit[r][middle]=p;
        if (!inCheck(transit,side)) candidates.push([r,end]);
      }
    }
    return candidates.filter(([tr,tc]) => b[tr][tc].toLowerCase()!=='k' &&
      !inCheck(positionAfter(b,state,{fr:r,fc:c,tr,tc}).board,side));
  }
  function allLegal(b, side, state) {
    const out = [];
    for(let r=0;r<8;r++) for(let c=0;c<8;c++) if(isOwn(b[r][c],side)) {
      legalMoves(b,r,c,state).forEach(([tr,tc]) => out.push({fr:r,fc:c,tr,tc}));
    }
    return out;
  }
  return { isOwn, inCheck, legalMoves, allLegal, cloneB, positionAfter };
})();
