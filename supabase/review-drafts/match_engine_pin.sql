-- NONDEPLOYABLE DEVELOPMENT DRAFT. No engine registration or public activation.
begin;
alter table public.matches add column engine_id text, add column rules_version integer;
alter table public.matches add constraint match_engine_pin_pair check (
  (engine_id is null and rules_version is null) or
  (engine_id is not null and rules_version is not null and
   engine_id='connect_four' and rules_version=1 and game_id='connect_four')
);
create function private.enforce_match_engine_pin()
returns trigger language plpgsql security invoker set search_path='' as $pin$
begin
  if TG_OP='INSERT' then
    if new.engine_id is not null or new.rules_version is not null then
      raise exception 'engine_pin_requires_activation' using errcode='55000';
    end if;
    return new;
  end if;
  if old.engine_id is not null then
    if new.engine_id is distinct from old.engine_id or new.rules_version is distinct from old.rules_version
       or new.game_id is distinct from old.game_id or new.game_mode is distinct from old.game_mode then
      raise exception 'immutable_engine_pin' using errcode='55000';
    end if;
  elsif new.engine_id is not null or new.rules_version is not null then
    if new.engine_id is null or new.rules_version is null
       or old.status<>'pending' or new.status<>'active'
       or old.game_id is distinct from new.game_id or old.game_mode is distinct from new.game_mode
       or new.game_mode is null or new.game_mode='single_screen'
       or new.version<>old.version+1 or old.public_state is distinct from '{}'::jsonb
       or new.public_state is distinct from private.connect_four_v1_replay('[]')
       or new.active_seat<>0
       or (select count(*) from public.match_players where match_id=old.id)<>2
       or exists(select 1 from public.match_players where match_id=old.id
         and (seat_index not in (0,1) or status<>'active' or is_ai or user_id is null or ai_tier is not null))
       or not exists(select 1 from public.match_players where match_id=old.id and seat_index=0 and user_id=old.creator_id)
       or exists(select 1 from public.match_private_states where match_id=old.id)
       or exists(select 1 from private.match_action_receipts where match_id=old.id) then
      raise exception 'invalid_engine_pin_transition' using errcode='55000';
    end if;
  end if;
  return new;
end $pin$;
revoke all on function private.enforce_match_engine_pin() from public, anon, authenticated, service_role;
create trigger enforce_match_engine_pin before insert or update on public.matches
for each row execute function private.enforce_match_engine_pin();
-- Future trusted writes through narrow RPCs, not direct service/client DML.
revoke insert, update, delete, truncate on public.matches,public.match_players,public.match_private_states
  from public, anon, authenticated, service_role;
-- Guard both overloads and alias under the existing match lock, after membership,
-- before any legacy receipt lookup or write. No change to unpinned behavior.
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
  if v_match.engine_id is not null then raise exception 'authoritative_match_requires_command' using errcode='55000'; end if;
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
  if v_match.engine_id is not null then raise exception 'authoritative_match_requires_command' using errcode='55000'; end if;
  v_request := jsonb_build_object('expected_version', p_expected_version, 'public_state', p_public_state, 'next_active_seat', p_next_active_seat, 'private_state', p_private_state);
  select * into v_receipt from private.match_action_receipts
    where match_id = p_match_id and actor_id = auth.uid() and action_id = p_action_id;
  if found then
    if v_receipt.request_payload is distinct from v_request then
      raise exception 'action_id_payload_mismatch' using errcode = '22023';
    end if;
    return v_receipt.acknowledgement;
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

  v_ack := jsonb_build_object('match_id', v_match.id, 'action_id', p_action_id, 'version', v_match.version,
    'active_seat', v_match.active_seat, 'updated_at', v_match.updated_at);
  insert into private.match_action_receipts(match_id, actor_id, action_id, request_payload, acknowledgement)
    values (p_match_id, auth.uid(), p_action_id, v_request, v_ack);
  return v_ack;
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
  if v_match.engine_id is not null then raise exception 'authoritative_match_requires_lifecycle' using errcode='55000'; end if;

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
commit;
