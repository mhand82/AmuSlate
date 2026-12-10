-- NONDEPLOYABLE DEVELOPMENT DRAFT. Pure deterministic intermediate AI policy v1.
-- No AI identity, seat mutation, scheduling, public RPC, or game activation.
begin;
create function private.connect_four_v1_ai_score(p_state jsonb,p_seat integer)
returns integer language plpgsql immutable security invoker set search_path='' as $score$
declare
  board integer[];
  score integer := 0;
  mine integer; theirs integer; token integer;
  row0 integer; col0 integer; d integer; k integer;
  rr integer; cc integer;
  dr integer[] := array[0,1,1,1];
  dc integer[] := array[1,0,1,-1];
  weights integer[] := array[0,1,5,25,0];
begin
  -- Internal leaf evaluator receives only canonical playing states from search.
  select array_agg(value::integer order by ord) into board
    from jsonb_array_elements_text(p_state->'board') with ordinality as e(value,ord);
  for row0 in 0..5 loop
    token:=board[row0*7+4];
    if token=p_seat+1 then score:=score+3;
    elsif token=2-p_seat then score:=score-3; end if;
    for col0 in 0..6 loop
      for d in 1..4 loop
        rr:=row0+3*dr[d]; cc:=col0+3*dc[d];
        if rr not between 0 and 5 or cc not between 0 and 6 then continue; end if;
        mine:=0; theirs:=0;
        for k in 0..3 loop
          token:=board[(row0+k*dr[d])*7+col0+k*dc[d]+1];
          if token=p_seat+1 then mine:=mine+1;
          elsif token=2-p_seat then theirs:=theirs+1; end if;
        end loop;
        if theirs=0 then score:=score+weights[mine+1]; end if;
        if mine=0 then score:=score-weights[theirs+1]; end if;
      end loop;
    end loop;
  end loop;
  return score;
end $score$;

create function private.connect_four_v1_ai_search(p_state jsonb,p_seat integer,p_depth integer)
returns integer language plpgsql immutable security invoker set search_path='' as $search$
declare
  turn_seat integer; col integer; child jsonb; value integer;
  best integer;
begin
  -- Root chooses one move, then at most two additional plies.
  if p_depth is null or p_depth not between 0 and 2 then
    raise exception 'invalid_ai_depth' using errcode='22023';
  end if;
  if p_state->>'outcome'='win' then
    return case when (p_state->>'winner_seat')::integer=p_seat
      then 100000+p_depth else -100000-p_depth end;
  elsif p_state->>'outcome'='draw' then return 0;
  end if;
  if p_depth=0 then return private.connect_four_v1_ai_score(p_state,p_seat); end if;
  turn_seat:=(p_state->>'next_seat')::integer;
  foreach col in array array[3,2,4,1,5,0,6] loop
    if p_state->'board'->(35+col) <> '0'::jsonb then continue; end if;
    child:=private.connect_four_v1_replay((p_state->'history')||jsonb_build_array(col));
    value:=private.connect_four_v1_ai_search(child,p_seat,p_depth-1);
    if best is null or (turn_seat=p_seat and value>best)
      or (turn_seat<>p_seat and value<best) then best:=value; end if;
  end loop;
  if best is null then raise exception 'invalid_ai_state' using errcode='22023'; end if;
  return best;
end $search$;

create function private.connect_four_v1_ai_command(p_state jsonb,p_seat integer)
returns jsonb language plpgsql immutable security invoker set search_path='' as $ai$
declare
  canonical jsonb; child jsonb; col integer; value integer;
  best integer; best_col integer;
begin
  canonical:=private.connect_four_v1_replay(p_state->'history');
  if p_state is distinct from canonical then raise exception 'invalid_engine_state' using errcode='22023'; end if;
  if canonical->>'outcome'<>'playing' then raise exception 'game_over' using errcode='55000'; end if;
  if p_seat is distinct from (canonical->>'next_seat')::integer then
    raise exception 'not_your_turn' using errcode='42501';
  end if;
  foreach col in array array[3,2,4,1,5,0,6] loop
    if canonical->'board'->(35+col) <> '0'::jsonb then continue; end if;
    child:=private.connect_four_v1_apply(canonical,p_seat,jsonb_build_object('column',col));
    value:=private.connect_four_v1_ai_search(child,p_seat,2);
    if best is null or value>best then best:=value; best_col:=col; end if;
    -- Immediate win is the maximum possible value; preserve deterministic tie order.
    exit when best=100002;
  end loop;
  if best_col is null then raise exception 'invalid_ai_state' using errcode='22023'; end if;
  return jsonb_build_object('column',best_col);
end $ai$;
revoke all on function private.connect_four_v1_ai_score(jsonb,integer),
  private.connect_four_v1_ai_search(jsonb,integer,integer),
  private.connect_four_v1_ai_command(jsonb,integer) from public,anon,authenticated,service_role;
commit;
