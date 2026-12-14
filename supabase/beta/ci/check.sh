#!/usr/bin/env bash
set -euo pipefail
[[ "${GITHUB_ACTIONS:-}" == true && "${RUNNER_ENVIRONMENT:-}" == github-hosted ]]
sql() { sudo -u postgres psql -X -h /var/run/postgresql -p 55432 -d postgres -q -v ON_ERROR_STOP=1 "$@"; }
base=supabase/beta
sql <<'SQL'
create role anon nologin;
create role authenticated nologin;
create role service_role nologin bypassrls;
create schema extensions;
create extension pgcrypto with schema extensions;
create schema auth;
create table auth.users(id uuid primary key,email text,email_confirmed_at timestamptz,is_anonymous boolean default false);
create function auth.uid() returns uuid language sql stable as $$
 select nullif(current_setting('request.jwt.claim.sub',true),'')::uuid
$$;
grant usage on schema auth to anon,authenticated;
SQL
for file in reference/supabase/migrations/*.sql "$base"/ci/*.sql supabase/review-drafts/preview_beta_feedback.sql; do
  echo "Applying $file"
  sql < "$file"
done
sql <<'SQL'
insert into auth.users(id,email,email_confirmed_at) values(gen_random_uuid(),'bot@example.invalid',now());
SQL
for file in "$base"/[0-9]*.sql; do
  echo "Installing $file"
  sql -1 -f - < "$file"
  if [[ $file == */01_questionnaire.sql ]]; then
    sql -c "insert into private.beta_roster(number,address) values(-1,'bot@example.invalid')"
  fi
done
sql -c "update cron.job set active=false where jobname in ('amuslate-beta-ai','amuslate-beta-bot')"
for file in "$base"/tests/*.sql; do
  echo "Testing $file"
  sql < "$file"
done

# Verify committed state across three separate database connections. Only
# the disposable cluster retains these synthetic users until runner disposal.
sql <<'SQL'
create table public.ci_resume(actor uuid,match_id uuid,action_id uuid,ack jsonb);
grant select,insert on public.ci_resume to authenticated;
insert into auth.users(id,email,email_confirmed_at) values(gen_random_uuid(),'human@example.invalid',now());
insert into private.beta_roster(address) values('human@example.invalid');
select set_config('request.jwt.claim.sub',id::text,false) from auth.users where email='human@example.invalid';
set role authenticated;
do $$
declare b uuid; m uuid;
begin
 perform public.register_player_account('CI','Player','PlayerFive','username');
 if public.activate_beta_identity() <> 'Beta User 5' then raise exception 'next identity'; end if;
 b:=(public.find_player_by_username('BetaTestBot')->>'account_id')::uuid;
 m:=(public.create_match(gen_random_uuid(),'connect_four','online',array[b])->>'match_id')::uuid;
 insert into public.ci_resume values(auth.uid(),m,gen_random_uuid(),null);
end $$;
reset role;
set role amuslate_ai_worker;
select private.beta_bot_tick();
SQL
sql <<'SQL'
set role authenticated;
do $$
declare x public.ci_resume;
begin
 select * into strict x from public.ci_resume;
 perform set_config('request.jwt.claim.sub',x.actor::text,true);
 perform public.start_authoritative_match(x.match_id,gen_random_uuid(),2);
 x.ack:=public.apply_authoritative_command(x.match_id,x.action_id,3,'{"column":2}');
 insert into public.ci_resume select x.*;
end $$;
SQL
sql <<'SQL'
set role amuslate_ai_worker;
select private.beta_bot_tick();
reset role;
set role authenticated;
do $$
declare x public.ci_resume; snapshot jsonb;
begin
 select * into strict x from public.ci_resume where ack is not null;
 perform set_config('request.jwt.claim.sub',x.actor::text,true);
 if x.ack is distinct from public.apply_authoritative_command(x.match_id,x.action_id,3,'{"column":2}')
 then raise exception 'retry after reconnect changed the acknowledgement'; end if;
 snapshot:=public.get_authoritative_match(x.match_id);
 if snapshot->>'version' is distinct from '5' or snapshot#>>'{seats,1,display_name}' is distinct from 'Beta Test Bot'
 then raise exception 'resume after automated reply failed'; end if;
end $$;
SQL
