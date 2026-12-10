-- NONDEPLOYABLE DEVELOPMENT DRAFT. Internal start admission only.
-- No public start RPC, no activation, no game state supplied by a client.
begin;
create function private.require_match_start_admission(
  p_match_id uuid, p_expected_version integer
) returns void language plpgsql security invoker set search_path = '' as $gate$
declare
  v_actor uuid := auth.uid();
  v_match public.matches%rowtype;
  v_game public.games%rowtype;
  v_count integer;
  v_min_seat integer;
  v_max_seat integer;
begin
  if v_actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null or p_expected_version is null or p_expected_version < 1 then
    raise exception 'invalid_start_request' using errcode='22023';
  end if;
  -- Same order as invitation admission; locks must survive through future
  -- initialization and activation in the SAME transaction, never across HTTP.
  lock table public.game_restrictions, public.group_members in share mode;
  select * into v_match from public.matches where id=p_match_id for update;
  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  if v_match.creator_id is distinct from v_actor or not exists (
    select 1 from public.match_players where match_id=p_match_id
      and seat_index=0 and user_id=v_actor and status='active' and not is_ai
  ) then raise exception 'match_access_denied' using errcode='42501'; end if;
  if v_match.status <> 'pending' or v_match.game_mode is null then
    raise exception 'match_not_startable' using errcode='55000';
  end if;
  if v_match.version <> p_expected_version then
    raise exception 'stale_match_version' using errcode='40001';
  end if;
  select * into v_game from public.games where id=v_match.game_id for share;
  if not found or not v_game.is_active or v_match.game_mode='single_screen'
     or (v_match.game_mode=any(v_game.supported_modes)) is not true then
    raise exception 'admission_denied' using errcode='42501';
  end if;
  select count(*),min(seat_index),max(seat_index)
    into v_count,v_min_seat,v_max_seat
    from public.match_players where match_id=p_match_id;
  if v_count < greatest(2,v_game.min_players) or v_count > least(32,v_game.max_players)
     or v_min_seat is distinct from 0 or v_max_seat is distinct from v_count-1 then
    raise exception 'invalid_start_roster' using errcode='55000';
  end if;
  -- Fail closed until a trusted game-specific AI capability/engine exists.
  if exists(select 1 from public.match_players where match_id=p_match_id
    and (status <> 'active' or is_ai or user_id is null or ai_tier is not null)) then
    raise exception 'roster_not_ready' using errcode='55000';
  end if;
  if exists(select 1 from public.match_players where match_id=p_match_id
    and not private.match_admission_allowed(v_match.game_id,user_id)) then
    raise exception 'admission_denied' using errcode='42501';
  end if;
  -- A pending bootstrap match must not contain pre-seeded client/game state.
  if v_match.active_seat <> 0 or v_match.public_state is distinct from '{}'::jsonb
     or exists(select 1 from public.match_private_states where match_id=p_match_id) then
    raise exception 'unexpected_pending_state' using errcode='55000';
  end if;
  -- Deliberately no UPDATE or receipt. A future trusted initializer must
  -- consume this gate atomically and enforce authoritative move rules.
end $gate$;
revoke all on function private.require_match_start_admission(uuid,integer)
  from public, anon, authenticated, service_role;
commit;
