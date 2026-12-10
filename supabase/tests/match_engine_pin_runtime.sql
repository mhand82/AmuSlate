-- Isolated CI only. Owner simulates trusted activation, never a public RPC.
begin;
insert into auth.users(id) values ('00000000-0000-0000-0000-000000000071'),('00000000-0000-0000-0000-000000000072'),('00000000-0000-0000-0000-000000000073');
insert into public.profiles(id,display_name) values ('00000000-0000-0000-0000-000000000071','pin-a'),('00000000-0000-0000-0000-000000000072','pin-b'),('00000000-0000-0000-0000-000000000073','pin-c');
insert into public.games(id,title,category) values ('connect_four','Connect Four','grid_strategy');
insert into public.matches(id,game_id,creator_id,status,game_mode) values
('10000000-0000-0000-0000-000000000071','connect_four','00000000-0000-0000-0000-000000000071','pending','online'),
('10000000-0000-0000-0000-000000000072','connect_four','00000000-0000-0000-0000-000000000071','active','online');
insert into public.match_players(match_id,seat_index,user_id,status)
select m.id,u.seat,u.uid,'active' from public.matches m cross join
(values (0,'00000000-0000-0000-0000-000000000071'::uuid),(1,'00000000-0000-0000-0000-000000000072'::uuid)) u(seat,uid)
where m.id in ('10000000-0000-0000-0000-000000000071','10000000-0000-0000-0000-000000000072');
do $test$
declare m uuid:='10000000-0000-0000-0000-000000000071'; l uuid:='10000000-0000-0000-0000-000000000072'; r text; t text;
begin
  foreach r in array array['anon','authenticated','service_role'] loop
    foreach t in array array['public.matches','public.match_players','public.match_private_states'] loop
      if has_table_privilege(r,t,'INSERT,UPDATE,DELETE,TRUNCATE') then raise exception 'direct DML leaked: % %',r,t; end if;
    end loop;
  end loop;
  begin update public.matches set engine_id='connect_four' where id=m;
    raise exception 'partial pin accepted'; exception when sqlstate '55000' then null; end;
  begin update public.matches set engine_id='connect_four',rules_version=1,status='active',version=2 where id=m;
    raise exception 'noncanonical pin accepted'; exception when sqlstate '55000' then null; end;
  begin update public.matches set engine_id='connect_four',rules_version=1,version=2,public_state=private.connect_four_v1_replay('[]') where id=l;
    raise exception 'legacy active match repinned'; exception when sqlstate '55000' then null; end;
  update public.matches set engine_id='connect_four',rules_version=1,status='active',version=2,public_state=private.connect_four_v1_replay('[]') where id=m;
  begin update public.matches set engine_id=null,rules_version=null where id=m;
    raise exception 'pin removed'; exception when sqlstate '55000' then null; end;
  begin update public.matches set rules_version=2 where id=m;
    raise exception 'pin changed'; exception when sqlstate '55000' then null; end;
  begin update public.matches set game_mode='single_screen' where id=m;
    raise exception 'mode changed'; exception when sqlstate '55000' then null; end;
  perform set_config('request.jwt.claim.sub','00000000-0000-0000-0000-000000000071',true);
  begin perform public.submit_move(m,2,'{"forged":true}',1,null);
    raise exception 'retired overload bypass'; exception when sqlstate '55000' then null; end;
end $test$;
set local role authenticated;
select set_config('request.jwt.claim.sub','00000000-0000-0000-0000-000000000071',true);
do $test$
declare m uuid:='10000000-0000-0000-0000-000000000071'; l uuid:='10000000-0000-0000-0000-000000000072'; a uuid:='20000000-0000-0000-0000-000000000071'; ack jsonb;
begin
  begin perform public.submit_move(m,a,2,'{"forged":true}',1,'{"secret":1}');
    raise exception 'canonical bypass'; exception when sqlstate '55000' then null; end;
  begin perform public.submit_move_idempotent(m,a,2,'{"forged":true}',1,null);
    raise exception 'alias bypass'; exception when sqlstate '55000' then null; end;
  begin perform public.quit_match(m,'self'); raise exception 'AI bypass'; exception when sqlstate '55000' then null; end;
  begin perform public.quit_match(m,'end'); raise exception 'end bypass'; exception when sqlstate '55000' then null; end;
  ack:=public.submit_move(l,a,1,'{"legacy":1}',1,null);
  if (ack->>'version')::int is distinct from 2 or public.submit_move(l,a,1,'{"legacy":1}',1,null) is distinct from ack then
    raise exception 'legacy retry regressed'; end if;
  perform set_config('request.jwt.claim.sub','00000000-0000-0000-0000-000000000073',true);
  begin perform public.submit_move(m,a,2,'{}',1,null); raise exception 'outsider bypass'; exception when sqlstate '42501' then null; end;
  begin perform public.quit_match(m,'self'); raise exception 'outsider quit bypass'; exception when sqlstate '42501' then null; end;
end $test$;
reset role;
do $test$
declare m uuid:='10000000-0000-0000-0000-000000000071';
begin
  if not exists(select 1 from public.matches where id=m and status='active' and version=2 and active_seat=0
    and engine_id='connect_four' and rules_version=1 and public_state=private.connect_four_v1_replay('[]'))
    or exists(select 1 from public.match_players where match_id=m and is_ai)
    or exists(select 1 from private.match_action_receipts where match_id=m)
    or exists(select 1 from public.match_private_states where match_id=m) then raise exception 'denial mutated pinned match'; end if;
end $test$;
rollback;
\echo MATCH_ENGINE_PIN_RUNTIME_PASSED
