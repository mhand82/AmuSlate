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
