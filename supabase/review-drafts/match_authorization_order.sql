-- Review draft only; not a deployable migration until database tests pass.
-- Preserves existing RPC signatures and grants.
create or replace function public.submit_move(
  p_match_id uuid,
  p_expected_version integer,
  p_public_state jsonb,
  p_next_active_seat integer,
  p_private_state jsonb default null
)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_match public.matches%rowtype;
  v_player public.match_players%rowtype;
begin
  if auth.uid() is null then raise exception 'authentication_required' using errcode = '28000'; end if;
  if p_expected_version is null then raise exception 'expected_version_required' using errcode = '22023'; end if;
  if p_public_state is null or jsonb_typeof(p_public_state) <> 'object'
     or pg_column_size(p_public_state) > 16384 then
    raise exception 'invalid_public_state' using errcode = '22023';
  end if;

  select * into v_match from public.matches where id = p_match_id for update;
  if not found then raise exception 'match_access_denied' using errcode = '42501'; end if;
  if not exists (select 1 from public.match_players where match_id = p_match_id and user_id = auth.uid() and status = 'active') then
    raise exception 'match_access_denied' using errcode = '42501';
  end if;
  if v_match.status <> 'active' then raise exception 'match_not_active' using errcode = '55000'; end if;
  if v_match.version <> p_expected_version then
    raise exception 'stale_match_version' using errcode = '40001',
      detail = jsonb_build_object('expected', p_expected_version, 'current', v_match.version)::text;
  end if;

  select * into v_player
    from public.match_players
   where match_id = p_match_id and seat_index = v_match.active_seat
     and user_id = auth.uid() and status = 'active'
   for update;
  if not found then raise exception 'not_your_turn' using errcode = '42501'; end if;

  if not exists (
    select 1 from public.match_players
     where match_id = p_match_id and seat_index = p_next_active_seat
       and status = 'active'
  ) then raise exception 'invalid_next_seat' using errcode = '22023'; end if;

  update public.matches
     set public_state = p_public_state,
         active_seat = p_next_active_seat,
         version = version + 1,
         updated_at = now()
   where id = p_match_id
   returning * into v_match;

  if p_private_state is not null then
    if jsonb_typeof(p_private_state) <> 'object' or pg_column_size(p_private_state) > 8192 then
      raise exception 'invalid_private_state' using errcode = '22023';
    end if;
    insert into public.match_private_states(match_id, user_id, private_state, updated_at)
    values (p_match_id, auth.uid(), p_private_state, now())
    on conflict (match_id, user_id)
    do update set private_state = excluded.private_state, updated_at = now();
  end if;

  return jsonb_build_object('match_id', v_match.id, 'version', v_match.version,
    'active_seat', v_match.active_seat, 'updated_at', v_match.updated_at);
end;
$$;

create or replace function public.quit_match(
  p_match_id uuid,
  p_mode text default 'self'
)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_match public.matches%rowtype;
  v_player public.match_players%rowtype;
begin
  if auth.uid() is null then raise exception 'authentication_required' using errcode = '28000'; end if;
  if p_mode is null or p_mode not in ('self', 'end') then raise exception 'invalid_quit_mode' using errcode = '22023'; end if;

  select * into v_match from public.matches where id = p_match_id for update;
  if not found then raise exception 'match_access_denied' using errcode = '42501'; end if;

  select * into v_player from public.match_players
   where match_id = p_match_id and user_id = auth.uid() and status in ('invited', 'active')
   order by seat_index limit 1 for update;
  if not found then raise exception 'match_access_denied' using errcode = '42501'; end if;
  if v_match.status not in ('pending', 'active') then raise exception 'match_not_joinable' using errcode = '55000'; end if;

  if v_match.creator_id <> auth.uid() and p_mode = 'end' then
    raise exception 'creator_only_end_match' using errcode = '42501';
  end if;

  if v_match.creator_id = auth.uid() and p_mode = 'end' then
    update public.matches set status = 'cancelled', version = version + 1, updated_at = now()
     where id = p_match_id returning * into v_match;
    return jsonb_build_object('match_id', p_match_id, 'status', v_match.status,
      'version', v_match.version, 'action', 'ended_for_everyone');
  end if;

  -- Creator "self" and every non-creator quit replace only that seat with intermediate AI.
  update public.match_players
     set user_id = null, is_ai = true, ai_tier = 'intermediate', status = 'active'
   where match_id = p_match_id and seat_index = v_player.seat_index;

  update public.matches set version = version + 1, updated_at = now()
   where id = p_match_id returning * into v_match;

  return jsonb_build_object('match_id', p_match_id, 'status', v_match.status,
    'version', v_match.version, 'seat_index', v_player.seat_index,
    'action', 'replaced_with_intermediate_ai');
end;
$$;

