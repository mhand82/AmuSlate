-- Review-only overlay. Apply after both base migrations and the exact move
-- release candidate from integration commit a1eb28aa0ce81c70259821ccac67d226aa813a2a.
begin;

create or replace function private.tic_tac_toe_outcome(board text)
returns text
language plpgsql immutable strict security invoker set search_path = ''
as $$
declare
  line integer[];
  mark text;
begin
  foreach line slice 1 in array array[
    [1,2,3],[4,5,6],[7,8,9],[1,4,7],[2,5,8],[3,6,9],[1,5,9],[3,5,7]
  ] loop
    mark := substr(board, line[1], 1);
    if mark in ('X', 'O') and mark = substr(board, line[2], 1)
                          and mark = substr(board, line[3], 1) then
      return mark;
    end if;
  end loop;
  if strpos(board, '-') = 0 then return 'draw'; end if;
  return null;
end;
$$;
revoke all on function private.tic_tac_toe_outcome(text) from public, anon, authenticated;

create or replace function private.assert_tic_tac_toe_move(
  previous_state jsonb, next_state jsonb, current_version integer,
  current_seat integer, next_seat integer
) returns void
language plpgsql immutable security invoker set search_path = ''
as $$
declare
  previous_board text;
  next_board text := next_state ->> 'board';
  mark text;
  x_count integer;
  o_count integer;
  index integer;
  changed integer := 0;
begin
  if previous_state = '{}'::jsonb and current_version = 1 then
    previous_board := '---------';
  else
    previous_board := previous_state ->> 'board';
    if previous_board is null or previous_board !~ '^[XO-]{9}$'
       or previous_state is distinct from jsonb_build_object('board', previous_board) then
      raise exception 'invalid_stored_tic_tac_toe_board' using errcode = '22023';
    end if;
  end if;
  if next_board is null or next_board !~ '^[XO-]{9}$'
     or next_state is distinct from jsonb_build_object('board', next_board) then
    raise exception 'invalid_tic_tac_toe_board' using errcode = '22023';
  end if;

  x_count := length(previous_board) - length(replace(previous_board, 'X', ''));
  o_count := length(previous_board) - length(replace(previous_board, 'O', ''));
  if current_version is distinct from x_count + o_count + 1
     or (x_count <> o_count and x_count <> o_count + 1)
     or current_seat is distinct from x_count - o_count
     or next_seat is distinct from 1 - current_seat then
    raise exception 'invalid_tic_tac_toe_turn' using errcode = '22023';
  end if;
  if private.tic_tac_toe_outcome(previous_board) is not null then
    raise exception 'tic_tac_toe_match_complete' using errcode = '22023';
  end if;
  mark := case current_seat when 0 then 'X' else 'O' end;
  for index in 1..9 loop
    if substr(previous_board, index, 1) <> substr(next_board, index, 1) then
      if substr(previous_board, index, 1) <> '-' or substr(next_board, index, 1) <> mark then
        raise exception 'invalid_tic_tac_toe_move' using errcode = '22023';
      end if;
      changed := changed + 1;
    end if;
  end loop;
  if changed <> 1 then
    raise exception 'tic_tac_toe_move_must_fill_one_square' using errcode = '22023';
  end if;
end;
$$;
revoke all on function private.assert_tic_tac_toe_move(jsonb,jsonb,integer,integer,integer)
  from public, anon, authenticated;

-- The second base migration already revokes direct authenticated UPDATE.
-- Preserve other games' insert policy and disallow pre-seeded Tic-tac-toe boards.
drop policy if exists matches_tic_tac_toe_initial_state on public.matches;
create policy matches_tic_tac_toe_initial_state on public.matches
  as restrictive for insert to authenticated
  with check (game_id <> 'tic-tac-toe' or (
    version = 1 and active_seat = 0
    and public_state in ('{}'::jsonb, '{"board":"---------"}'::jsonb)
    and status in ('pending', 'active')
  ));

-- Keep the existing receipt lookup before validation so an accepted retry
-- returns the original receipt even after later moves or a winning turn.
create or replace function public.submit_move_idempotent(
  p_match_id uuid,
  p_action_id uuid,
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
  v_request jsonb;
  v_receipt private.match_action_receipts%rowtype;
  v_ack jsonb;
  v_tic_tac_toe_complete boolean := false;
begin
  if auth.uid() is null then raise exception 'authentication_required' using errcode = '28000'; end if;
  if p_action_id is null then raise exception 'action_id_required' using errcode = '22023'; end if;
  if p_private_state is not null and (jsonb_typeof(p_private_state) <> 'object' or pg_column_size(p_private_state) > 8192) then raise exception 'invalid_private_state' using errcode = '22023'; end if;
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
  v_request := jsonb_build_object('expected_version', p_expected_version, 'public_state', p_public_state, 'next_active_seat', p_next_active_seat, 'private_state', p_private_state);
  select * into v_receipt from private.match_action_receipts
    where match_id = p_match_id and actor_id = auth.uid() and action_id = p_action_id;
  if found then
    if v_receipt.request_payload is distinct from v_request then
      raise exception 'action_id_payload_mismatch' using errcode = '22023';
    end if;
    return v_receipt.acknowledgement;
  end if;
  if v_match.status <> 'active' then
    if v_match.game_id = 'tic-tac-toe' and v_match.status = 'completed' then
      raise exception 'tic_tac_toe_match_complete' using errcode = '22023';
    end if;
    raise exception 'match_not_active' using errcode = '55000';
  end if;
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

  if v_match.game_id = 'tic-tac-toe' then
    if p_private_state is not null then
      raise exception 'tic_tac_toe_has_no_private_state' using errcode = '22023';
    end if;
    perform private.assert_tic_tac_toe_move(
      v_match.public_state, p_public_state, v_match.version,
      v_match.active_seat, p_next_active_seat
    );
    v_tic_tac_toe_complete := private.tic_tac_toe_outcome(p_public_state->>'board') is not null;
  end if;

  update public.matches
     set public_state = p_public_state,
         status = case when v_tic_tac_toe_complete then 'completed' else v_match.status end,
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

  v_ack := jsonb_build_object('match_id', v_match.id, 'action_id', p_action_id, 'version', v_match.version,
    'active_seat', v_match.active_seat, 'updated_at', v_match.updated_at);
  insert into private.match_action_receipts(match_id, actor_id, action_id, request_payload, acknowledgement)
    values (p_match_id, auth.uid(), p_action_id, v_request, v_ack);
  return v_ack;
end;
$$;

commit;
