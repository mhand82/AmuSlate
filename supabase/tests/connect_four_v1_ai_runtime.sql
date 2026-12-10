-- Isolated PostgreSQL regression; pure AI policy only, no match mutation.
begin;
do $test$
declare
  s jsonb; cmd jsonb; next_state jsonb; h jsonb;
  seat integer; role_name text; fn text;
begin
  foreach role_name in array array['anon','authenticated','service_role'] loop
    foreach fn in array array['private.connect_four_v1_ai_score(jsonb,integer)',
      'private.connect_four_v1_ai_search(jsonb,integer,integer)',
      'private.connect_four_v1_ai_command(jsonb,integer)'] loop
      if has_function_privilege(role_name,fn,'EXECUTE') then
        raise exception 'AI execute leaked to %: %',role_name,fn;
      end if;
    end loop;
  end loop;
  -- Unique immediate win and mandatory immediate block, for each seat.
  foreach h in array array['[0,6,1,6,2,5]'::jsonb,'[6,0,6,1,5,2,5]'::jsonb,
    '[6,0,6,1,5,2]'::jsonb,'[0,6,1,6,2]'::jsonb] loop
    s:=private.connect_four_v1_replay(h);
    seat:=(s->>'next_seat')::integer;
    cmd:=private.connect_four_v1_ai_command(s,seat);
    if cmd is distinct from '{"column":3}'::jsonb then raise exception 'missed tactical move: % => %',h,cmd; end if;
    next_state:=private.connect_four_v1_apply(s,seat,cmd);
    if h in ('[0,6,1,6,2,5]'::jsonb,'[6,0,6,1,5,2,5]'::jsonb) then
      if next_state->>'outcome' is distinct from 'win' or (next_state->>'winner_seat')::integer is distinct from seat then
        raise exception 'AI tactical win not completed';
      end if;
    elsif next_state->>'outcome' is distinct from 'playing' then raise exception 'unexpected terminal block'; end if;
  end loop;
  -- Determinism, full columns, legal command shape, late draw with one legal column.
  foreach h in array array['[]'::jsonb,'[3,3,3,3,3,3]'::jsonb,'[3,2,4,3,2,4]'::jsonb,
    '[2,2,2,6,5,1,3,6,2,6,0,1,5,0,3,4,2,2,5,4,3,1,1,4,4,0,6,3,1,3,0,3,1,0,6,5,4,0,4,6,5]'::jsonb] loop
    s:=private.connect_four_v1_replay(h);
    seat:=(s->>'next_seat')::integer;
    cmd:=private.connect_four_v1_ai_command(s,seat);
    if cmd is distinct from private.connect_four_v1_ai_command(s,seat) then raise exception 'non-deterministic command'; end if;
    next_state:=private.connect_four_v1_apply(s,seat,cmd);
    if jsonb_array_length(next_state->'history')<>jsonb_array_length(h)+1 then raise exception 'not one legal move'; end if;
    if h='[3,3,3,3,3,3]'::jsonb and cmd='{"column":3}'::jsonb then raise exception 'full column chosen'; end if;
    if jsonb_array_length(h)=41 and (cmd is distinct from '{"column":5}'::jsonb or next_state->>'outcome' is distinct from 'draw') then
      raise exception 'forced draw missed';
    end if;
  end loop;
  s:=private.connect_four_v1_replay('[]');
  begin perform private.connect_four_v1_ai_command(s,1); raise exception 'wrong turn accepted';
    exception when sqlstate '42501' then null; end;
  begin perform private.connect_four_v1_ai_command(s,null); raise exception 'null seat accepted';
    exception when sqlstate '42501' then null; end;
  begin perform private.connect_four_v1_ai_command(s||'{"board":[]}'::jsonb,0); raise exception 'forged state accepted';
    exception when sqlstate '22023' then null; end;
  begin perform private.connect_four_v1_ai_command(null,0); raise exception 'null state accepted';
    exception when sqlstate '22023' then null; end;
  begin perform private.connect_four_v1_ai_command(private.connect_four_v1_replay('[0,0,1,1,2,2,3]'),0);
    raise exception 'terminal state accepted'; exception when sqlstate '55000' then null; end;
  begin perform private.connect_four_v1_ai_search(s,0,3); raise exception 'unbounded search accepted';
    exception when sqlstate '22023' then null; end;
  raise notice 'PASS: deterministic bounded Connect Four intermediate AI policy';
end $test$;
rollback;
