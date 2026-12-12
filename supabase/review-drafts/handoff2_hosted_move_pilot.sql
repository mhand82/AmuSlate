-- One-move hosted acceptance test. This schema has no public table access.
-- The test match is seeded separately for the confirmed account.
create schema amuslate_move_pilot;
revoke all on schema amuslate_move_pilot from public, anon, authenticated;

create table amuslate_move_pilot.matches (
  id uuid primary key,
  owner_id uuid not null references auth.users(id) on delete cascade,
  version integer not null default 1 check (version between 1 and 2),
  board text not null default '---------' check (board ~ '^[-X]{9}$'),
  active_seat integer not null default 0 check (active_seat between 0 and 1),
  action_id uuid,
  request jsonb,
  receipt jsonb,
  constraint pilot_receipt_consistency check (
    (version = 1 and action_id is null and request is null and receipt is null)
    or (version = 2 and action_id is not null and request is not null and receipt is not null)
  )
);
alter table amuslate_move_pilot.matches enable row level security;
revoke all on table amuslate_move_pilot.matches from public, anon, authenticated;

create function public.amuslate_pilot_submit_move(
  p_match_id uuid, p_action_id uuid, p_expected_version integer,
  p_public_state jsonb, p_next_active_seat integer, p_private_state jsonb default null
) returns jsonb
language plpgsql security definer set search_path = ''
as $$
declare
  actor uuid := auth.uid();
  current_match amuslate_move_pilot.matches%rowtype;
  requested_board text := p_public_state ->> 'board';
  requested_move jsonb;
  accepted jsonb;
begin
  if actor is null or coalesce(auth.jwt() ->> 'is_anonymous', 'false') <> 'false' then
    raise exception 'player_session_required' using errcode = '42501';
  end if;
  if p_match_id is null or p_action_id is null or p_expected_version is null
     or p_next_active_seat is distinct from 1 or p_private_state is not null
     or requested_board is null or requested_board !~ '^[-X]{9}$'
     or length(replace(requested_board, '-', '')) <> 1
     or p_public_state is distinct from jsonb_build_object('board', requested_board) then
    raise exception 'invalid_pilot_move' using errcode = '22023';
  end if;

  select * into current_match
    from amuslate_move_pilot.matches
    where id = p_match_id and owner_id = actor
    for update;
  if not found then raise exception 'pilot_match_access_denied' using errcode = '42501'; end if;

  requested_move := jsonb_build_object('version', p_expected_version, 'board', requested_board);
  if current_match.action_id = p_action_id then
    if current_match.request is distinct from requested_move then
      raise exception 'action_id_payload_mismatch' using errcode = '22023';
    end if;
    return current_match.receipt;
  end if;
  if current_match.version <> p_expected_version then
    raise exception 'stale_match_version' using errcode = '40001';
  end if;
  if current_match.version <> 1 or current_match.board <> '---------' then
    raise exception 'pilot_move_already_confirmed' using errcode = '22023';
  end if;

  accepted := jsonb_build_object('match_id', p_match_id, 'action_id', p_action_id,
                                 'version', 2, 'active_seat', 1, 'updated_at', now());
  update amuslate_move_pilot.matches
    set version = 2, board = requested_board, active_seat = 1,
        action_id = p_action_id, request = requested_move, receipt = accepted
    where id = p_match_id;
  return accepted;
end;
$$;
revoke all on function public.amuslate_pilot_submit_move(uuid,uuid,integer,jsonb,integer,jsonb)
  from public, anon, authenticated;
grant execute on function public.amuslate_pilot_submit_move(uuid,uuid,integer,jsonb,integer,jsonb)
  to authenticated;
