-- NONDEPLOYABLE DEVELOPMENT DRAFT. Pure private Connect Four rules, v1.
-- No match mutation, public RPC, catalog registration or engine certification.
begin;
create function private.connect_four_v1_replay(p_history jsonb)
returns jsonb language plpgsql immutable security invoker set search_path = '' as $engine$
declare
  b integer[] := array_fill(0, array[42]);
  h integer[] := array_fill(0, array[7]);
  item jsonb;
  c integer; r integer; token integer; n integer := 0;
  d integer; signum integer; rr integer; cc integer; streak integer;
  dr integer[] := array[0,1,1,1];
  dc integer[] := array[1,0,1,-1];
  winner integer := null;
  outcome text := 'playing';
begin
  if p_history is null or jsonb_typeof(p_history) <> 'array' then
    raise exception 'invalid_engine_history' using errcode='22023';
  end if;
  if jsonb_array_length(p_history)>42 then
    raise exception 'invalid_engine_history' using errcode='22023';
  end if;
  for item in select value from jsonb_array_elements(p_history) loop
    if outcome <> 'playing' then
      raise exception 'move_after_game_over' using errcode='22023';
    end if;
    if jsonb_typeof(item) <> 'number' or item::text !~ '^[0-6]$' then
      raise exception 'invalid_column' using errcode='22023';
    end if;
    c := (item::text)::integer;
    r := h[c+1];
    if r=6 then raise exception 'column_full' using errcode='22023'; end if;
    token := (n % 2)+1;
    b[r*7+c+1] := token;
    h[c+1] := r+1;
    n := n+1;
    for d in 1..4 loop
      streak := 1;
      foreach signum in array array[-1,1] loop
        rr := r + signum*dr[d]; cc := c + signum*dc[d];
        while rr between 0 and 5 and cc between 0 and 6 loop
          exit when b[rr*7+cc+1] <> token;
          streak := streak+1;
          rr := rr + signum*dr[d]; cc := cc + signum*dc[d];
        end loop;
      end loop;
      if streak>=4 then winner := token-1; outcome := 'win'; exit; end if;
    end loop;
    if outcome='playing' and n=42 then outcome := 'draw'; end if;
  end loop;
  return jsonb_build_object('rules_version',1,'board',to_jsonb(b),'history',p_history,
    'outcome',outcome,'winner_seat',winner,
    'next_seat',case when outcome='playing' then n%2 else null end);
end $engine$;

create function private.connect_four_v1_apply(p_state jsonb,p_actor_seat integer,p_command jsonb)
returns jsonb language plpgsql immutable security invoker set search_path = '' as $engine$
declare
  canonical jsonb;
  col jsonb;
begin
  canonical := private.connect_four_v1_replay(p_state->'history');
  if p_state is distinct from canonical then
    raise exception 'invalid_engine_state' using errcode='22023';
  end if;
  if canonical->>'outcome' <> 'playing' then
    raise exception 'game_over' using errcode='55000';
  end if;
  if p_actor_seat is distinct from (canonical->>'next_seat')::integer then
    raise exception 'not_your_turn' using errcode='42501';
  end if;
  if p_command is null or jsonb_typeof(p_command) <> 'object' then
    raise exception 'invalid_command' using errcode='22023';
  end if;
  col := p_command->'column';
  if col is null or p_command is distinct from jsonb_build_object('column',col)
     or jsonb_typeof(col) <> 'number' or col::text !~ '^[0-6]$' then
    raise exception 'invalid_command' using errcode='22023';
  end if;
  return private.connect_four_v1_replay((canonical->'history') || jsonb_build_array(col));
end $engine$;
revoke all on function private.connect_four_v1_replay(jsonb),
  private.connect_four_v1_apply(jsonb,integer,jsonb) from public, anon, authenticated, service_role;
commit;
