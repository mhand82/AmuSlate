# Isolated GitHub Actions service. Apply the same ordered match drafts as firmware CI.
set -eu
test "$PGHOST" = 127.0.0.1
cd reference/supabase
psql -X -v ON_ERROR_STOP=1 <<'SQL'
create role anon nologin;
create role authenticated nologin;
create role service_role nologin bypassrls;
create role amuslate_ai_worker nologin noinherit;
create role amuslate_auth_admin_test nologin;
create role amuslate_postgrest_test login noinherit password 'test-only';
grant anon, authenticated, service_role to amuslate_postgrest_test;
create schema extensions;
create extension pgcrypto with schema extensions;
grant usage on schema auth to authenticated, anon, amuslate_auth_admin_test;
grant select, delete on auth.users to amuslate_auth_admin_test;
SQL
for file in migrations/*.sql; do psql -Xq -v ON_ERROR_STOP=1 -f "$file"; done
for draft in multiplayer_release_candidate match_seat_invariants match_bootstrap match_start_admission \
  connect_four_v1_engine connect_four_v1_ai match_engine_pin match_lifecycle authoritative_actions \
  authoritative_cancel authoritative_quit authoritative_ai_turns authoritative_ai_worker_access \
  account_erasure authoritative_multiplayer_api account_profiles device_location_consent scoped_admin_policy \
  device_pairing device_recovery_permissions; do
  psql -Xq -v ON_ERROR_STOP=1 -f "review-drafts/$draft.sql"
done
psql -Xq -v ON_ERROR_STOP=1 -f ../../supabase/review-drafts/preview_connect_four_lobbies.sql
psql -Xq -v ON_ERROR_STOP=1 -f ../../supabase/review-drafts/preview_match_messages.sql
psql -Xq -v ON_ERROR_STOP=1 -f ../../supabase/review-drafts/preview_human_game_alerts.sql
psql -Xq -v ON_ERROR_STOP=1 -f ../../supabase/review-drafts/preview_owner_controls.sql
psql -Xq -v ON_ERROR_STOP=1 -f ../../supabase/review-drafts/preview_match_conflicts.sql
psql -Xq -v ON_ERROR_STOP=1 -f ../../supabase/review-drafts/preview_match_list.sql
psql -Xq -v ON_ERROR_STOP=1 -f ../../supabase/review-drafts/preview_beta_feedback.sql
# Install the portal RPCs before PostgREST builds its schema cache.
for migration in 01_questionnaire 05_csv 06_reserve; do
  psql -Xq -1 -v ON_ERROR_STOP=1 -f "../../supabase/beta/$migration.sql"
done
