-- Isolated PostgreSQL only. No public engine access or game activation.
begin;
do $test$
declare
  s jsonb;
  t jsonb;
  h jsonb;
  bad jsonb;
  role_name text;
begin
  foreach role_name in array array['anon','authenticated','service_role'] loop
    if has_function_privilege(role_name,'private.connect_four_v1_replay(jsonb)','EXECUTE')
       or has_function_privilege(role_name,'private.connect_four_v1_apply(jsonb,integer,jsonb)','EXECUTE') then
      raise exception 'engine execution leaked to %',role_name;
    end if;
  end loop;
  s := private.connect_four_v1_replay('[]');
  if s->>'outcome' is distinct from 'playing' or s->>'next_seat' is distinct from '0'
     or s->'winner_seat' is distinct from 'null'::jsonb
     or s->'board' is distinct from to_jsonb(array_fill(0,array[42])) then
    raise exception 'bad initial state';
  end if;
  t := private.connect_four_v1_apply(s,0,'{"column":3}');
  if t->'board'->3 is distinct from '1'::jsonb or t->>'next_seat' is distinct from '1'
     or t->'history' is distinct from '[3]'::jsonb then raise exception 'bad first move'; end if;
  t := private.connect_four_v1_apply(t,1,'{"column":3}');
  if t->'board'->10 is distinct from '2'::jsonb or t->>'next_seat' is distinct from '0' then
    raise exception 'gravity or alternation failed';
  end if;
  foreach h in array array[
    '[0,0,1,1,2,2,3]'::jsonb,
    '[0,1,0,1,0,1,0]'::jsonb,
    '[0,1,1,2,4,2,2,3,4,3,5,3,3]'::jsonb,
    '[6,5,5,4,2,4,4,3,2,3,1,3,3]'::jsonb
  ] loop
    t := private.connect_four_v1_replay(h);
    if t->>'outcome' is distinct from 'win' or t->>'winner_seat' is distinct from '0'
       or t->'next_seat' is distinct from 'null'::jsonb then raise exception 'win not recognized: %',h; end if;
  end loop;
  t := private.connect_four_v1_replay('[6,0,6,1,5,2,5,3]');
  if t->>'outcome' is distinct from 'win' or t->>'winner_seat' is distinct from '1' then
    raise exception 'second player win not recognized';
  end if;
  t := private.connect_four_v1_replay('[2,2,2,6,5,1,3,6,2,6,0,1,5,0,3,4,2,2,5,4,3,1,1,4,4,0,6,3,1,3,0,3,1,0,6,5,4,0,4,6,5,5]');
  if t->>'outcome' is distinct from 'draw' or t->'next_seat' is distinct from 'null'::jsonb
     or t->'winner_seat' is distinct from 'null'::jsonb then raise exception 'draw not recognized'; end if;
  begin perform private.connect_four_v1_apply(t,0,'{"column":0}'); raise exception 'terminal move accepted';
  exception when sqlstate '55000' then null; end;
  begin perform private.connect_four_v1_apply(s,1,'{"column":0}'); raise exception 'wrong turn accepted';
  exception when sqlstate '42501' then null; end;
  begin perform private.connect_four_v1_apply(s,null,'{"column":0}'); raise exception 'null seat accepted';
  exception when sqlstate '42501' then null; end;
  foreach bad in array array[null::jsonb,'null'::jsonb,'{}'::jsonb,'[]'::jsonb,
    '{"column":7}'::jsonb,'{"column":-1}'::jsonb,'{"column":1.5}'::jsonb,
    '{"column":"1"}'::jsonb,'{"column":null}'::jsonb,'{"column":1,"next_seat":0}'::jsonb] loop
    begin perform private.connect_four_v1_apply(s,0,bad); raise exception 'invalid command accepted: %',bad;
    exception when sqlstate '22023' then null; end;
  end loop;
  foreach bad in array array[
    s || '{"rules_version":2}'::jsonb,s || '{"outcome":"win"}'::jsonb,
    s || '{"board":[]}'::jsonb,s || '{"next_seat":1}'::jsonb,
    s || '{"history":[0]}'::jsonb,s || '{"extra":true}'::jsonb
  ] loop
    begin perform private.connect_four_v1_apply(bad,0,'{"column":0}'); raise exception 'forged state accepted';
    exception when sqlstate '22023' then null; end;
  end loop;
  foreach h in array array['[0,0,0,0,0,0,0]'::jsonb,'[0,0,1,1,2,2,3,4]'::jsonb,
    '[7]'::jsonb,'[null]'::jsonb,'[1.1]'::jsonb,'{}'::jsonb,null::jsonb] loop
    begin perform private.connect_four_v1_replay(h); raise exception 'invalid history accepted';
    exception when sqlstate '22023' then null; end;
  end loop;
  t := private.connect_four_v1_replay('[0,0,0,0,0,0]');
  begin perform private.connect_four_v1_apply(t,0,'{"column":0}'); raise exception 'full column accepted';
  exception when sqlstate '22023' then null; end;
  raise notice 'PASS: Connect Four v1 private engine rules';
end $test$;
rollback;
