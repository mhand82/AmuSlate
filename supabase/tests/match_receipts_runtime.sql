\set ON_ERROR_STOP on
begin;
insert into auth.users(id) values ('00000000-0000-0000-0000-000000000001'),('00000000-0000-0000-0000-000000000002'),('00000000-0000-0000-0000-000000000003');
insert into public.profiles(id,display_name) values ('00000000-0000-0000-0000-000000000001','test-a'),('00000000-0000-0000-0000-000000000002','test-b'),('00000000-0000-0000-0000-000000000003','test-c');
insert into public.games(id,title,category) values ('test','Test','grid_strategy');
insert into public.matches(id,game_id,creator_id,status) values ('10000000-0000-0000-0000-000000000001','test','00000000-0000-0000-0000-000000000001','active');
insert into public.match_players(match_id,seat_index,user_id,status) values
('10000000-0000-0000-0000-000000000001',0,'00000000-0000-0000-0000-000000000001','active'),
('10000000-0000-0000-0000-000000000001',1,'00000000-0000-0000-0000-000000000002','active');
set local role authenticated;
select set_config('request.jwt.claim.sub','00000000-0000-0000-0000-000000000001',true);
do $$
declare m uuid := '10000000-0000-0000-0000-000000000001'; a uuid := '20000000-0000-0000-0000-000000000001'; ack jsonb;
begin
ack := public.submit_move(m,a,1,'{"move":1}',1,null);
if (ack->>'version')::int is distinct from 2 then raise exception 'wrong version'; end if;
if public.submit_move(m,a,1,'{"move":1}',1,null) is distinct from ack then raise exception 'retry mismatch'; end if;
begin
perform public.submit_move(m,a,1,'{"move":2}',1,null);
raise exception 'changed payload accepted';
exception when sqlstate '22023' then null; end;
begin
perform public.submit_move(m,'20000000-0000-0000-0000-000000000002',1,'{}',1,null);
raise exception 'stale version accepted';
exception when sqlstate '40001' then null; end;
perform set_config('request.jwt.claim.sub','00000000-0000-0000-0000-000000000003',true);
begin
perform public.submit_move(m,a,1,'{"move":1}',1,null);
raise exception 'nonmember accepted';
exception when sqlstate '42501' then null; end;
begin
perform public.submit_move(m,1,'{}',1,null);
raise exception 'legacy nonmember accepted';
exception when sqlstate '42501' then null; end;
perform set_config('request.jwt.claim.sub','00000000-0000-0000-0000-000000000002',true);
ack := public.submit_move(m,'20000000-0000-0000-0000-000000000003',2,'{"move":2}',0,null);
if (ack->>'version')::int is distinct from 3 then raise exception 'second player failed'; end if;
end $$;
reset role;
do $$ begin
if has_function_privilege('authenticated','public.submit_move(uuid,integer,jsonb,integer,jsonb)','EXECUTE') then raise exception 'legacy bypass remains'; end if;
if has_function_privilege('anon','public.submit_move(uuid,uuid,integer,jsonb,integer,jsonb)','EXECUTE') then raise exception 'anonymous execution granted'; end if;
end $$;
do $$ begin
if (select count(*) from private.match_action_receipts) <> 2 then raise exception 'receipt count mismatch'; end if;
end $$;
rollback;
\echo MATCH_RECEIPTS_RUNTIME_PASSED
