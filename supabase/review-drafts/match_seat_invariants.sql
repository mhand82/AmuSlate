-- DEVELOPMENT DRAFT ONLY. Not a hosted migration.
-- Apply after multiplayer_release_candidate.sql in isolated PostgreSQL.
-- This is a deliberately incomplete cutover: creation RPC must be supplied
-- before release. Existing privileged fixture/bootstrap paths remain usable.
begin;
revoke insert on public.matches, public.match_players from public, anon, authenticated;
-- Fail rather than silently rewrite existing duplicate seats.
create unique index match_players_unique_human
  on public.match_players(match_id,user_id) where user_id is not null;
commit;
