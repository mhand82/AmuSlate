\set ON_ERROR_STOP on
begin;
insert into auth.users(id) values
 ('00000000-0000-0000-0000-000000000031'),
 ('00000000-0000-0000-0000-000000000032'),
 ('00000000-0000-0000-0000-000000000033'),
 ('00000000-0000-0000-0000-000000000034');
insert into public.profiles(id,display_name)
 select id,'start-'||id::text from auth.users where id in
 ('00000000-0000-0000-0000-000000000031','00000000-0000-0000-0000-000000000032',
  '00000000-0000-0000-0000-000000000033','00000000-0000-0000-0000-000000000034');
insert into public.games(id,title,category,supported_modes,min_players,max_players)
 values ('start-test','Start test','grid_strategy',array['async_test'],2,3);
insert into public.groups(id,name) values ('20000000-0000-0000-0000-000000000031','Start group');
insert into public.game_restrictions(game_id,target_group_id)
 values ('start-test','20000000-0000-0000-0000-000000000031');
do $privileges$ begin
 if has_function_privilege('anon','private.require_match_start_admission(uuid,integer)','EXECUTE')
 or has_function_privilege('authenticated','private.require_match_start_admission(uuid,integer)','EXECUTE')
 or has_function_privilege('service_role','private.require_match_start_admission(uuid,integer)','EXECUTE')
 or has_table_privilege('authenticated','public.matches','UPDATE')
 then raise exception 'unsafe start privileges'; end if;
end $privileges$;
-- The privileged fixture invokes the internal gate with simulated human JWTs.
-- The gate is never granted to clients; bootstrap/accept/quit use real RPCs.
do $test$
declare
 a uuid:='00000000-0000-0000-0000-000000000031';
 b uuid:='00000000-0000-0000-0000-000000000032';
 c uuid:='00000000-0000-0000-0000-000000000033';
 d uuid:='00000000-0000-0000-0000-000000000034';
 m uuid;
 scenario integer;
 expected text;
begin
 perform set_config('request.jwt.claim.sub',a::text,true);
 set local role authenticated;
 m:=(public.create_match('10000000-0000-0000-0000-000000000031','start-test','async_test',array[b,c])->>'match_id')::uuid;
 begin
   perform private.require_match_start_admission(m,1);
   raise exception 'client invoked private gate';
 exception when sqlstate '42501' then null; end;
 reset role;
 perform set_config('request.jwt.claim.sub','',true);
 begin
   perform private.require_match_start_admission(m,1);
   raise exception 'unauthenticated start gate allowed';
 exception when sqlstate '28000' then null; end;
 perform set_config('request.jwt.claim.sub',d::text,true);
 begin
   perform private.require_match_start_admission(m,1);
   raise exception 'outsider allowed';
 exception when sqlstate '42501' then null; end;
 begin
   perform private.require_match_start_admission('ffffffff-ffff-ffff-ffff-ffffffffffff',1);
   raise exception 'missing match allowed';
 exception when sqlstate '42501' then null; end;
 perform set_config('request.jwt.claim.sub',a::text,true);
 begin
   perform private.require_match_start_admission(m,1);
   raise exception 'unaccepted roster allowed';
 exception when sqlstate '55000' then null; end;
 set local role authenticated;
 perform set_config('request.jwt.claim.sub',b::text,true);
 perform public.accept_match_invitation(m);
 perform set_config('request.jwt.claim.sub',c::text,true);
 perform public.accept_match_invitation(m);
 reset role;
 begin
   perform private.require_match_start_admission(m,3);
   raise exception 'noncreator start allowed';
 exception when sqlstate '42501' then null; end;
 perform set_config('request.jwt.claim.sub',a::text,true);
 begin
   perform private.require_match_start_admission(m,2);
   raise exception 'stale start allowed';
 exception when sqlstate '40001' then null; end;
 perform private.require_match_start_admission(m,3);
 -- Each changed condition is isolated by a deliberately rolled-back
 -- subtransaction after verifying the exact denial SQLSTATE.
 for scenario in 1..10 loop
   begin
     case scenario
       when 1 then insert into public.game_restrictions(game_id,target_user_id) values('start-test',b);
       when 2 then insert into public.group_members(group_id,user_id) values('20000000-0000-0000-0000-000000000031',c);
       when 3 then update public.games set is_active=false where id='start-test';
       when 4 then update public.games set supported_modes=array['single_screen'] where id='start-test';
       when 5 then update public.games set max_players=2 where id='start-test';
       when 6 then update public.games set min_players=4,max_players=4 where id='start-test';
       when 7 then update public.match_players set seat_index=4 where match_id=m and seat_index=2;
       when 8 then update public.matches set public_state='{"untrusted":true}' where id=m;
       when 9 then insert into public.match_private_states(match_id,user_id,private_state) values(m,b,'{"untrusted":true}');
       when 10 then update public.matches set status='cancelled' where id=m;
     end case;
     expected:=case when scenario<=4 then '42501' else '55000' end;
     begin
       perform private.require_match_start_admission(m,3);
       raise exception 'invalid start allowed: %',scenario;
     exception when others then
       if SQLSTATE is distinct from expected then raise; end if;
     end;
     raise exception 'fixture_rollback' using errcode='P9001';
   exception when sqlstate 'P9001' then null;
   end;
   perform private.require_match_start_admission(m,3);
 end loop;
 if not exists(select 1 from public.matches where id=m and status='pending' and version=3
     and public_state='{}'::jsonb and active_seat=0)
   or exists(select 1 from public.match_private_states where match_id=m)
   or (select count(*) from public.match_players where match_id=m and status='active' and not is_ai)<>3
 then raise exception 'start gate mutated state'; end if;
 set local role authenticated;
 perform set_config('request.jwt.claim.sub',b::text,true);
 perform public.quit_match(m,'self');
 reset role;
 perform set_config('request.jwt.claim.sub',a::text,true);
 begin
   perform private.require_match_start_admission(m,4);
   raise exception 'unsupported AI start allowed';
 exception when sqlstate '55000' then null; end;
 if not exists(select 1 from public.matches where id=m and status='pending' and version=4)
 then raise exception 'AI denial mutated match'; end if;
end $test$;
rollback;
\echo MATCH_START_ADMISSION_RUNTIME_PASSED
