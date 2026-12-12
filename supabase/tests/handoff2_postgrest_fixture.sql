\set ON_ERROR_STOP on
\ir ../review-drafts/handoff2_tic_tac_toe_rules.sql
\ir handoff2_tic_tac_toe_runtime.sql
begin;

create role handoff2_authenticator login noinherit password 'handoff2-fixture-only';
grant anon, authenticated to handoff2_authenticator;

-- Local stand-in for Supabase Auth's database helper. PostgREST verifies the
-- signature and supplies the transaction-local claims before calling this.
create or replace function auth.uid() returns uuid language sql stable as $$
  select (nullif(current_setting('request.jwt.claims', true), '')::jsonb ->> 'sub')::uuid
$$;

insert into auth.users(id) values
 ('71000000-0000-0000-0000-000000000001'),
 ('71000000-0000-0000-0000-000000000002'),
 ('71000000-0000-0000-0000-000000000003');
insert into public.profiles(id,display_name) values
 ('71000000-0000-0000-0000-000000000001','HTTP owner'),
 ('71000000-0000-0000-0000-000000000002','HTTP recipient'),
 ('71000000-0000-0000-0000-000000000003','HTTP nonmember');
insert into public.games(id,title,category) values ('httptest','HTTP test','grid_strategy');
insert into public.matches(id,game_id,creator_id,status)
values ('72000000-0000-0000-0000-000000000001','httptest','71000000-0000-0000-0000-000000000001','active');
insert into public.games(id,title,category) values ('tic-tac-toe','Tic-tac-toe','grid_strategy');
insert into public.matches(id,game_id,creator_id,status)
values
 ('72000000-0000-0000-0000-000000000002','tic-tac-toe','71000000-0000-0000-0000-000000000001','active'),
 ('72000000-0000-0000-0000-000000000003','tic-tac-toe','71000000-0000-0000-0000-000000000001','active');
insert into public.match_players(match_id,seat_index,user_id,status) values
 ('72000000-0000-0000-0000-000000000001',0,'71000000-0000-0000-0000-000000000001','active'),
 ('72000000-0000-0000-0000-000000000001',1,'71000000-0000-0000-0000-000000000002','active'),
 ('72000000-0000-0000-0000-000000000002',0,'71000000-0000-0000-0000-000000000001','active'),
 ('72000000-0000-0000-0000-000000000002',1,'71000000-0000-0000-0000-000000000002','active'),
 ('72000000-0000-0000-0000-000000000003',0,'71000000-0000-0000-0000-000000000001','active'),
 ('72000000-0000-0000-0000-000000000003',1,'71000000-0000-0000-0000-000000000002','active');
insert into public.devices(id,hardware_uid,friendly_name,claim_code_hash)
values ('73000000-0000-0000-0000-000000000001','http-fixture-board','Fixture board',
        encode(extensions.digest('http-claim-fixture-code','sha256'),'hex'));

commit;
