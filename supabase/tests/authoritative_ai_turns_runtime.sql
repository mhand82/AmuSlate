-- Isolated owner fixture; rolled back. No hosted access.
begin;
insert into auth.users(id) values ('00000000-0000-0000-0000-0000000000c1'),('00000000-0000-0000-0000-0000000000c2');
insert into public.profiles(id,display_name) values
  ('00000000-0000-0000-0000-0000000000c1','ai-a'),('00000000-0000-0000-0000-0000000000c2','ai-b');
insert into public.games(id,title,category,min_players,max_players,supported_modes)
  values ('connect_four','Connect Four','grid_strategy',2,2,array['online']);

do $test$
declare
  a uuid:='00000000-0000-0000-0000-0000000000c1';
  b uuid:='00000000-0000-0000-0000-0000000000c2';
  m uuid;
  ack jsonb;
  role_name text;
  col integer;
  v integer;
begin
  foreach role_name in array array['anon','authenticated','service_role'] loop
    if has_function_privilege(role_name,'private.poll_authoritative_ai_worker()','EXECUTE')
       or has_function_privilege(role_name,'private.execute_authoritative_ai_turn(uuid,integer)','EXECUTE')
       or has_function_privilege(role_name,'private.process_next_authoritative_ai_turn()','EXECUTE')
       or has_table_privilege(role_name,'private.authoritative_ai_jobs','SELECT,INSERT,UPDATE,DELETE')
       or has_table_privilege(role_name,'private.authoritative_ai_receipts','SELECT,INSERT,UPDATE,DELETE')
       or has_table_privilege(role_name,'private.authoritative_ai_turns','SELECT') then
      raise exception 'AI worker privileges leaked to %', role_name;
    end if;
  end loop;

  if not has_function_privilege('amuslate_ai_worker','private.poll_authoritative_ai_worker()','EXECUTE')
     or has_function_privilege('amuslate_ai_worker','private.process_next_authoritative_ai_turn()','EXECUTE')
     or has_function_privilege('amuslate_ai_worker','private.execute_authoritative_ai_turn(uuid,integer)','EXECUTE')
     or has_table_privilege('amuslate_ai_worker','private.authoritative_ai_jobs','SELECT,INSERT,UPDATE,DELETE')
     or has_table_privilege('amuslate_ai_worker','private.authoritative_ai_receipts','SELECT,INSERT,UPDATE,DELETE')
     or has_table_privilege('amuslate_ai_worker','public.matches','SELECT,INSERT,UPDATE,DELETE')
     or has_table_privilege('amuslate_ai_worker','public.match_players','SELECT,INSERT,UPDATE,DELETE')
  then raise exception 'AI scheduler has incorrect privileges'; end if;

  insert into public.matches(game_id,creator_id,status,game_mode)
    values ('connect_four',a,'pending','online') returning id into m;
  insert into public.match_players(match_id,seat_index,user_id,status)
    values (m,0,a,'active'),(m,1,b,'active');
  perform set_config('request.jwt.claim.sub',a::text,true);
  perform private.start_authoritative_match(m,gen_random_uuid(),1);
  perform set_config('request.jwt.claim.sub',b::text,true);
  perform private.quit_authoritative_match(m,gen_random_uuid(),2);
  if exists(select 1 from private.authoritative_ai_jobs where match_id=m)
     or private.execute_authoritative_ai_turn(m,3) is not null then
    raise exception 'AI tried to play on a human turn after off-turn quit';
  end if;

  perform set_config('request.jwt.claim.sub',a::text,true);
  perform private.apply_authoritative_command(m,gen_random_uuid(),3,'{"column":0}');
  perform set_config('request.jwt.claim.sub','',true);
  if not exists(select 1 from private.authoritative_ai_jobs where match_id=m and expected_version=4)
     or private.execute_authoritative_ai_turn(m,3) is not null then
    raise exception 'missing job or stale AI execution';
  end if;

  -- Simulate losing the transaction after executing but before committing.
  begin
    ack:=private.process_next_authoritative_ai_turn();
    if ack is null then raise exception 'worker did not pick up scheduled AI turn'; end if;
    raise exception 'simulate worker rollback' using errcode='ZX001';
  exception when sqlstate 'ZX001' then null;
  end;
  if not exists(select 1 from private.authoritative_ai_jobs where match_id=m and expected_version=4)
    or exists(select 1 from private.authoritative_ai_receipts where match_id=m)
    or not exists(select 1 from public.matches where id=m and version=4 and public_state->'history'='[0]'::jsonb)
  then raise exception 'rollback lost job or leaked execution'; end if;

  ack:=private.process_next_authoritative_ai_turn();
  if (ack->>'match_id')::uuid is distinct from m or (ack->>'version')::int is distinct from 5
    or (ack->>'seat_index')::int is distinct from 1 or (ack->>'ai_policy_version')::int is distinct from 1
    or exists(select 1 from private.authoritative_ai_jobs where match_id=m)
    or private.execute_authoritative_ai_turn(m,4) is distinct from ack
    or private.process_next_authoritative_ai_turn() is not null
    or not exists(select 1 from public.matches where id=m and version=5 and active_seat=0
        and public_state=private.connect_four_v1_apply(private.connect_four_v1_replay('[0]'),1,ack->'command'))
  then raise exception 'AI state, receipt or queue mismatch'; end if;

  -- Drive a second match to an immediate AI win and preserve the natural result.
  insert into public.matches(game_id,creator_id,status,game_mode)
    values ('connect_four',a,'pending','online') returning id into m;
  insert into public.match_players(match_id,seat_index,user_id,status)
    values (m,0,a,'active'),(m,1,b,'active');
  perform set_config('request.jwt.claim.sub',a::text,true);
  perform private.start_authoritative_match(m,gen_random_uuid(),1);
  v:=2;
  foreach col in array array[0,0,1,1,2,2] loop
    perform set_config('request.jwt.claim.sub',case when v%2=0 then a else b end::text,true);
    perform private.apply_authoritative_command(m,gen_random_uuid(),v,jsonb_build_object('column',col));
    v:=v+1;
  end loop;
  perform set_config('request.jwt.claim.sub',a::text,true);
  perform private.quit_authoritative_match(m,gen_random_uuid(),8);
  ack:=private.process_next_authoritative_ai_turn();
  if ack->>'status' is distinct from 'completed' or ack->'command' is distinct from '{"column":3}'::jsonb
    or not exists(select 1 from public.matches where id=m and version=10 and active_seat is null
        and public_state->>'winner_seat'='0')
    or exists(select 1 from private.authoritative_ai_jobs where match_id=m)
    or private.execute_authoritative_ai_turn(m,9) is distinct from ack
    or private.execute_authoritative_ai_turn(m,10) is not null
  then raise exception 'AI natural terminal state or receipt mismatch'; end if;

  raise notice 'PASS: private AI queue, pinned policy, rollback recovery, exact retry, legal turns and natural completion';
end $test$;
rollback;
