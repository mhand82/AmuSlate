\set ON_ERROR_STOP on
begin;
do $$ begin
if has_table_privilege('authenticated','public.matches','INSERT') or
   has_table_privilege('authenticated','public.match_players','INSERT') or
   has_table_privilege('anon','public.matches','INSERT') or
   has_table_privilege('anon','public.match_players','INSERT') then
  raise exception 'direct insert privilege remains';
end if;
end $$;
insert into auth.users(id) values ('00000000-0000-0000-0000-000000000011');
insert into public.profiles(id,display_name) values ('00000000-0000-0000-0000-000000000011','seat-test');
insert into public.games(id,title,category) values ('seat-test','Seat test','grid_strategy');
insert into public.matches(id,game_id,creator_id) values ('10000000-0000-0000-0000-000000000011','seat-test','00000000-0000-0000-0000-000000000011');
insert into public.match_players(match_id,seat_index,user_id,status) values ('10000000-0000-0000-0000-000000000011',0,'00000000-0000-0000-0000-000000000011','active');
do $$ begin
  insert into public.match_players(match_id,seat_index,user_id) values ('10000000-0000-0000-0000-000000000011',1,'00000000-0000-0000-0000-000000000011');
  raise exception 'duplicate human accepted';
exception when unique_violation then null;
end $$;
insert into public.match_players(match_id,seat_index,is_ai,ai_tier,status) values
('10000000-0000-0000-0000-000000000011',1,true,'intermediate','active'),
('10000000-0000-0000-0000-000000000011',2,true,'intermediate','active');
rollback;
\echo MATCH_SEAT_INVARIANTS_RUNTIME_PASSED
