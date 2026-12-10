\set ON_ERROR_STOP on
begin;
insert into auth.users(id) values
 ('00000000-0000-0000-0000-000000000021'),
 ('00000000-0000-0000-0000-000000000022'),
 ('00000000-0000-0000-0000-000000000023'),
 ('00000000-0000-0000-0000-000000000024');
insert into public.profiles(id,display_name)
 select id,'bootstrap-'||id::text from auth.users where id in
 ('00000000-0000-0000-0000-000000000021','00000000-0000-0000-0000-000000000022',
  '00000000-0000-0000-0000-000000000023','00000000-0000-0000-0000-000000000024');
insert into public.games(id,title,category,supported_modes,min_players,max_players)
 values ('bootstrap-test','Bootstrap test','grid_strategy',array['async_test'],2,3);
insert into public.game_restrictions(game_id,target_user_id)
 values('bootstrap-test','00000000-0000-0000-0000-000000000024');
do $$ begin
 if has_function_privilege('anon','public.create_match(uuid,text,text,uuid[])','EXECUTE')
 or has_function_privilege('anon','public.accept_match_invitation(uuid)','EXECUTE')
 or has_table_privilege('authenticated','private.match_creation_receipts','SELECT')
 or has_table_privilege('authenticated','private.match_acceptance_receipts','SELECT')
 then raise exception 'unsafe privileges'; end if;
end $$;
set local role authenticated;
do $$
declare
 a uuid:='00000000-0000-0000-0000-000000000021';
 b uuid:='00000000-0000-0000-0000-000000000022';
 c uuid:='00000000-0000-0000-0000-000000000023';
 d uuid:='00000000-0000-0000-0000-000000000024';
 k uuid:='10000000-0000-0000-0000-000000000021';
 k2 uuid:='10000000-0000-0000-0000-000000000022';
 m uuid; ack jsonb; accepted jsonb;
begin
 perform set_config('request.jwt.claim.sub','',true);
 begin
   perform public.create_match(k,'bootstrap-test','async_test',array[b]);
   raise exception 'anonymous create allowed';
 exception when sqlstate '28000' then null; end;
 perform set_config('request.jwt.claim.sub',a::text,true);
 begin
   perform public.create_match(k2,'bootstrap-test','async_test',array[b,b]);
   raise exception 'duplicate invite accepted';
 exception when sqlstate '22023' then null; end;
 begin
   perform public.create_match(k2,'bootstrap-test','single_screen',array[b]);
   raise exception 'invalid mode accepted';
 exception when sqlstate '22023' then null; end;
 begin
   perform public.create_match(k2,'bootstrap-test','async_test',array[d]);
   raise exception 'restricted invite accepted';
 exception when sqlstate '42501' then null; end;
 ack:=public.create_match(k,'bootstrap-test','async_test',array[b]);
 m:=(ack->>'match_id')::uuid;
 if ack is distinct from public.create_match(k,'bootstrap-test','async_test',array[b])
 then raise exception 'create retry changed'; end if;
 begin
   perform public.create_match(k,'bootstrap-test','async_test',array[c]);
   raise exception 'changed payload accepted';
 exception when sqlstate '22023' then null; end;
 if (select count(*) from public.match_players where match_id=m) <> 2
 or not exists(select 1 from public.match_players where match_id=m and seat_index=0 and user_id=a and status='active')
 or not exists(select 1 from public.match_players where match_id=m and seat_index=1 and user_id=b and status='invited')
 then raise exception 'invalid bootstrap seats'; end if;
 perform set_config('request.jwt.claim.sub',c::text,true);
 begin
   perform public.accept_match_invitation(m);
   raise exception 'outsider accepted invite';
 exception when sqlstate '42501' then null; end;
 begin
   perform public.accept_match_invitation('ffffffff-ffff-ffff-ffff-ffffffffffff');
   raise exception 'missing match leaked';
 exception when sqlstate '42501' then null; end;
 perform set_config('request.jwt.claim.sub',b::text,true);
 accepted:=public.accept_match_invitation(m);
 if accepted->>'version' is distinct from '2' or accepted->>'seat_index' is distinct from '1'
 or accepted->>'status' is distinct from 'pending'
 or accepted is distinct from public.accept_match_invitation(m)
 then raise exception 'acceptance/retry mismatch'; end if;
 if not exists(select 1 from public.matches where id=m and version=2 and status='pending')
 or not exists(select 1 from public.match_players where match_id=m and user_id=b and status='active' and not is_ai)
 then raise exception 'invalid accepted seat'; end if;
 perform set_config('request.jwt.claim.sub',a::text,true);
 if ack is distinct from public.create_match(k,'bootstrap-test','async_test',array[b])
 then raise exception 'original create ack lost'; end if;
end $$;
reset role;
do $$ begin
 if (select count(*) from public.matches where game_id='bootstrap-test') <> 1
 or (select count(*) from private.match_creation_receipts where actor_id='00000000-0000-0000-0000-000000000021') <> 1
 then raise exception 'duplicate or orphan match'; end if;
end $$;
-- Fresh acceptance is evaluated against current admission policy and catalog.
-- Change policy as the privileged fixture owner, invoke RPC as authenticated.
insert into public.games(id,title,category,supported_modes,min_players,max_players)
 values ('admission-test','Admission test','grid_strategy',array['async_test'],2,3);
insert into public.groups(id,name) values
 ('20000000-0000-0000-0000-000000000021','Admission group');
insert into public.group_members(group_id,user_id) values
 ('20000000-0000-0000-0000-000000000021','00000000-0000-0000-0000-000000000024');
insert into public.game_restrictions(game_id,target_group_id) values
 ('admission-test','20000000-0000-0000-0000-000000000021');
set local role authenticated;
do $$
declare
 a uuid:='00000000-0000-0000-0000-000000000021';
 b uuid:='00000000-0000-0000-0000-000000000022';
 c uuid:='00000000-0000-0000-0000-000000000023';
 d uuid:='00000000-0000-0000-0000-000000000024';
 k uuid:='10000000-0000-0000-0000-000000000023';
begin
 perform set_config('request.jwt.claim.sub',a::text,true);
 begin
   perform public.create_match(k,'admission-test','async_test',array[d]);
   raise exception 'group restricted invite accepted';
 exception when sqlstate '42501' then null; end;
 perform public.create_match(k,'admission-test','async_test',array[b,c]);
end $$;
reset role;
-- Test each changed condition in isolation and ensure the rejected call
-- leaves the match version, reserved seat and receipt unchanged.
do $$
declare
 m uuid:=(select id from public.matches where game_id='admission-test');
 b uuid:='00000000-0000-0000-0000-000000000022';
 scenario integer;
begin
 for scenario in 1..6 loop
   case scenario
     when 1 then insert into public.game_restrictions(game_id,target_user_id) values('admission-test',b);
     when 2 then insert into public.group_members(group_id,user_id) values('20000000-0000-0000-0000-000000000021',b);
     when 3 then update public.games set max_players=2 where id='admission-test';
     when 4 then update public.games set supported_modes=array['single_screen'] where id='admission-test';
     when 5 then update public.games set is_active=false where id='admission-test';
     when 6 then update public.games set min_players=4,max_players=4 where id='admission-test';
   end case;
   set local role authenticated;
   perform set_config('request.jwt.claim.sub',b::text,true);
   begin
     perform public.accept_match_invitation(m);
     raise exception 'changed admission condition accepted: %',scenario;
   exception when sqlstate '42501' then null; end;
   reset role;
   if not exists(select 1 from public.matches where id=m and version=1 and status='pending')
      or not exists(select 1 from public.match_players where match_id=m and user_id=b and seat_index=1 and status='invited')
      or exists(select 1 from private.match_acceptance_receipts where match_id=m and actor_id=b)
   then raise exception 'denied admission mutated state: %',scenario; end if;
   case scenario
     when 1 then delete from public.game_restrictions where game_id='admission-test' and target_user_id=b;
     when 2 then delete from public.group_members where group_id='20000000-0000-0000-0000-000000000021' and user_id=b;
     when 3 then update public.games set max_players=3 where id='admission-test';
     when 4 then update public.games set supported_modes=array['async_test'] where id='admission-test';
     when 5 then update public.games set is_active=true where id='admission-test';
     when 6 then update public.games set min_players=2,max_players=3 where id='admission-test';
   end case;
 end loop;
end $$;
-- Restore eligibility, then accept once. Later policy changes must not
-- turn an existing immutable acknowledgement into a second admission.
set local role authenticated;
do $$
declare
 m uuid:=(select id from public.matches where game_id='admission-test');
 a jsonb;
begin
 perform set_config('request.jwt.claim.sub','00000000-0000-0000-0000-000000000022',true);
 a:=public.accept_match_invitation(m);
 if a->>'version' is distinct from '2' or a->>'seat_index' is distinct from '1'
 then raise exception 'restored eligibility failed'; end if;
end $$;
reset role;
insert into public.game_restrictions(game_id,target_user_id)
 values('admission-test','00000000-0000-0000-0000-000000000022');
set local role authenticated;
do $$
declare
 m uuid:=(select id from public.matches where game_id='admission-test');
 a jsonb;
begin
 perform set_config('request.jwt.claim.sub','00000000-0000-0000-0000-000000000022',true);
 a:=public.accept_match_invitation(m);
 if a->>'version' is distinct from '2'
 or not exists(select 1 from public.matches where id=m and version=2 and status='pending')
 then raise exception 'accepted retry did not preserve acknowledgement'; end if;
end $$;
reset role;
rollback;
\echo MATCH_BOOTSTRAP_RUNTIME_PASSED
