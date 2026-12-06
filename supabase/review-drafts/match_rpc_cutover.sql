-- Apply after authorization and receipt drafts in test database.
-- Canonical six-argument endpoint; preserve idempotent alias for transitional clients.
create or replace function public.submit_move(
 p_match_id uuid, p_action_id uuid, p_expected_version integer,
 p_public_state jsonb, p_next_active_seat integer, p_private_state jsonb default null
) returns jsonb language sql security invoker set search_path = ''
as $$ select public.submit_move_idempotent(p_match_id,p_action_id,p_expected_version,p_public_state,p_next_active_seat,p_private_state) $$;
revoke all on function public.submit_move(uuid,uuid,integer,jsonb,integer,jsonb) from public, anon;
grant execute on function public.submit_move(uuid,uuid,integer,jsonb,integer,jsonb) to authenticated;
revoke all on function public.submit_move(uuid,integer,jsonb,integer,jsonb) from public, anon, authenticated;
