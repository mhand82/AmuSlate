-- Atomic staging migration. Run inside a single transaction.
set local lock_timeout='3s';
do $guard_beta$ begin
 if exists(select from public.device_alert_outbox) or exists(select from public.matches) then raise exception 'recheck staging baseline'; end if;
end $guard_beta$;
create role amuslate_ai_worker nologin noinherit;

-- multiplayer_release_candidate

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


-- Review draft: apply after existing migrations and authorization draft in isolated test database only.
-- Full request retained for exact JSONB comparison; retention and privacy review required.
create table private.match_action_receipts (
 match_id uuid not null references public.matches(id) on delete cascade,
 actor_id uuid not null references public.profiles(id) on delete cascade,
 action_id uuid not null,
 request_payload jsonb not null,
 acknowledgement jsonb not null,
 created_at timestamptz not null default now(),
 primary key (match_id, actor_id, action_id)
);
alter table private.match_action_receipts enable row level security;
revoke all on private.match_action_receipts from public, anon, authenticated;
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


revoke all on function public.submit_move_idempotent(uuid,uuid,integer,jsonb,integer,jsonb) from public, anon;
grant execute on function public.submit_move_idempotent(uuid,uuid,integer,jsonb,integer,jsonb) to authenticated;
-- Legacy submit_move remains available until client migration; must be retired before enforcing universal idempotency.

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



-- match_seat_invariants

revoke insert on public.matches, public.match_players from public, anon, authenticated;
-- Fail rather than silently rewrite existing duplicate seats.
create unique index match_players_unique_human
  on public.match_players(match_id,user_id) where user_id is not null;


-- match_bootstrap

alter table public.matches add column game_mode text;
create table private.match_creation_receipts (
  actor_id uuid not null references public.profiles(id) on delete cascade,
  action_id uuid not null,
  match_id uuid not null references public.matches(id) on delete cascade,
  request jsonb not null,
  ack jsonb not null,
  primary key(actor_id, action_id)
);
create table private.match_acceptance_receipts (
  match_id uuid not null references public.matches(id) on delete cascade,
  actor_id uuid not null references public.profiles(id) on delete cascade,
  ack jsonb not null,
  primary key(match_id, actor_id)
);
revoke all on private.match_creation_receipts, private.match_acceptance_receipts
  from public, anon, authenticated;

create function private.match_admission_allowed(p_game_id text, p_user_id uuid)
returns boolean language sql stable security definer set search_path = '' as $$
  select exists(select 1 from private.beta_roster r join public.profiles p on p.id=r.account_id where r.account_id=p_user_id)
    and not exists (
      select 1 from public.game_restrictions r
       where r.game_id = p_game_id and (
         r.target_user_id = p_user_id or exists (
           select 1 from public.group_members gm
            where gm.group_id = r.target_group_id and gm.user_id = p_user_id
         )
       )
    );
$$;
revoke all on function private.match_admission_allowed(text,uuid)
  from public, anon, authenticated;

create function public.create_match(
  p_action_id uuid, p_game_id text, p_game_mode text, p_invited_users uuid[]
) returns jsonb language plpgsql security definer set search_path = '' as $$
declare
  v_actor uuid := auth.uid();
  v_game public.games%rowtype;
  v_receipt private.match_creation_receipts%rowtype;
  v_match_id uuid;
  v_request jsonb;
  v_ack jsonb;
  v_count integer;
begin
  if v_actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_action_id is null or p_game_id is null or p_game_mode is null
      or p_invited_users is null then
    raise exception 'invalid_creation_request' using errcode='22023';
  end if;
  if coalesce(array_ndims(p_invited_users),0) <> 1
     or cardinality(p_invited_users) not between 1 and 31 then
    raise exception 'invalid_invitation_count' using errcode='22023';
  end if;
  if array_position(p_invited_users,null::uuid) is not null
     or v_actor = any(p_invited_users)
     or (select count(distinct u) from unnest(p_invited_users) as t(u)) <> cardinality(p_invited_users) then
    raise exception 'invalid_invitees' using errcode='22023';
  end if;
  v_count := 1 + cardinality(p_invited_users);
  v_request := jsonb_build_object('game_id',p_game_id,'game_mode',p_game_mode,'invitees',to_jsonb(p_invited_users));
  -- Serialize same actor/action; hash collisions only cause extra waiting.
  perform pg_advisory_xact_lock(hashtextextended(v_actor::text || ':' || p_action_id::text,0));
  select * into v_receipt from private.match_creation_receipts
   where actor_id=v_actor and action_id=p_action_id;
  if found then
    if not exists(select 1 from public.match_players where match_id=v_receipt.match_id
          and user_id=v_actor and status='active' and not is_ai) then
      raise exception 'match_access_denied' using errcode='42501';
    end if;
    if v_receipt.request is distinct from v_request then
      raise exception 'action_payload_conflict' using errcode='22023';
    end if;
    return v_receipt.ack;
  end if;
  -- Coarse admission-policy locks, draft only: serialize against policy writes.
  lock table public.game_restrictions, public.group_members in share mode;
  select * into v_game from public.games where id=p_game_id for share;
  if not found or not v_game.is_active or p_game_mode='single_screen'
     or (p_game_mode = any(v_game.supported_modes)) is not true
     or v_count < v_game.min_players or v_count > v_game.max_players then
    raise exception 'game_or_mode_unavailable' using errcode='22023';
  end if;
  if not private.match_admission_allowed(p_game_id,v_actor)
    or exists(select 1 from unnest(p_invited_users) as t(u)
               where not private.match_admission_allowed(p_game_id,u)) then
    raise exception 'admission_denied' using errcode='42501';
  end if;
  insert into public.matches(game_id,game_mode,creator_id,status,active_seat)
    values(p_game_id,p_game_mode,v_actor,'pending',0) returning id into v_match_id;
  insert into public.match_players(match_id,seat_index,user_id,status)
    values(v_match_id,0,v_actor,'active');
  insert into public.match_players(match_id,seat_index,user_id,status)
    select v_match_id,ord::integer,u,'invited'
      from unnest(p_invited_users) with ordinality as t(u,ord);
  v_ack := jsonb_build_object('match_id',v_match_id,'action_id',p_action_id,
    'version',1,'status','pending','seat_index',0);
  insert into private.match_creation_receipts(actor_id,action_id,match_id,request,ack)
    values(v_actor,p_action_id,v_match_id,v_request,v_ack);
  return v_ack;
end $$;

create function public.accept_match_invitation(p_match_id uuid)
returns jsonb language plpgsql security definer set search_path = '' as $$
declare
  v_actor uuid := auth.uid();
  v_match public.matches%rowtype;
  v_player public.match_players%rowtype;
  v_game public.games%rowtype;
  v_ack jsonb;
  v_roster_count integer;
begin
  if v_actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null then raise exception 'invalid_match_id' using errcode='22023'; end if;
  lock table public.game_restrictions, public.group_members in share mode;
  -- Same parent lock order as submit_move and quit_match.
  select * into v_match from public.matches where id=p_match_id for update;
  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  select * into v_player from public.match_players where match_id=p_match_id
    and user_id=v_actor and not is_ai and status in ('invited','active') for update;
  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  select ack into v_ack from private.match_acceptance_receipts
    where match_id=p_match_id and actor_id=v_actor;
  if found and v_player.status='active' then return v_ack; end if;
  if v_player.status <> 'invited' then
    raise exception 'match_access_denied' using errcode='42501';
  end if;
  if v_match.status <> 'pending' or v_match.game_mode is null then
    raise exception 'match_not_joinable' using errcode='55000';
  end if;
  select * into v_game from public.games where id=v_match.game_id for share;
  if not found or not v_game.is_active or v_match.game_mode='single_screen'
     or (v_match.game_mode = any(v_game.supported_modes)) is not true
     or not private.match_admission_allowed(v_match.game_id,v_actor) then
    raise exception 'admission_denied' using errcode='42501';
  end if;
  -- A catalog change can invalidate a previously valid reservation count.
  -- Count all reserved/occupied seats, including intermediate AI replacements.
  -- Parent match lock serializes existing roster mutations.
  select count(*) into v_roster_count from public.match_players
    where match_id=p_match_id;
  if v_roster_count < v_game.min_players or v_roster_count > v_game.max_players then
    raise exception 'admission_denied' using errcode='42501';
  end if;
  update public.match_players set status='active'
   where match_id=p_match_id and seat_index=v_player.seat_index;
  update public.matches set version=version+1,updated_at=now()
    where id=p_match_id returning * into v_match;
  v_ack := jsonb_build_object('match_id',p_match_id,'version',v_match.version,
    'seat_index',v_player.seat_index,'status',v_match.status);
  insert into private.match_acceptance_receipts(match_id,actor_id,ack)
    values(p_match_id,v_actor,v_ack);
  return v_ack;
end $$;
revoke all on function public.create_match(uuid,text,text,uuid[]) from public, anon, authenticated;
revoke all on function public.accept_match_invitation(uuid) from public, anon, authenticated;
grant execute on function public.create_match(uuid,text,text,uuid[]) to authenticated;
grant execute on function public.accept_match_invitation(uuid) to authenticated;


-- match_start_admission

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


-- connect_four_v1_engine

create function private.connect_four_v1_replay(p_history jsonb)
returns jsonb language plpgsql immutable security invoker set search_path = '' as $engine$
declare
  b integer[] := array_fill(0, array[42]);
  h integer[] := array_fill(0, array[7]);
  item jsonb;
  c integer; r integer; token integer; n integer := 0;
  d integer; signum integer; rr integer; cc integer; streak integer;
  dr integer[] := array[0,1,1,1];
  dc integer[] := array[1,0,1,-1];
  winner integer := null;
  outcome text := 'playing';
begin
  if p_history is null or jsonb_typeof(p_history) <> 'array' then
    raise exception 'invalid_engine_history' using errcode='22023';
  end if;
  if jsonb_array_length(p_history)>42 then
    raise exception 'invalid_engine_history' using errcode='22023';
  end if;
  for item in select value from jsonb_array_elements(p_history) loop
    if outcome <> 'playing' then
      raise exception 'move_after_game_over' using errcode='22023';
    end if;
    if jsonb_typeof(item) <> 'number' or item::text !~ '^[0-6]$' then
      raise exception 'invalid_column' using errcode='22023';
    end if;
    c := (item::text)::integer;
    r := h[c+1];
    if r=6 then raise exception 'column_full' using errcode='22023'; end if;
    token := (n % 2)+1;
    b[r*7+c+1] := token;
    h[c+1] := r+1;
    n := n+1;
    for d in 1..4 loop
      streak := 1;
      foreach signum in array array[-1,1] loop
        rr := r + signum*dr[d]; cc := c + signum*dc[d];
        while rr between 0 and 5 and cc between 0 and 6 loop
          exit when b[rr*7+cc+1] <> token;
          streak := streak+1;
          rr := rr + signum*dr[d]; cc := cc + signum*dc[d];
        end loop;
      end loop;
      if streak>=4 then winner := token-1; outcome := 'win'; exit; end if;
    end loop;
    if outcome='playing' and n=42 then outcome := 'draw'; end if;
  end loop;
  return jsonb_build_object('rules_version',1,'board',to_jsonb(b),'history',p_history,
    'outcome',outcome,'winner_seat',winner,
    'next_seat',case when outcome='playing' then n%2 else null end);
end $engine$;

create function private.connect_four_v1_apply(p_state jsonb,p_actor_seat integer,p_command jsonb)
returns jsonb language plpgsql immutable security invoker set search_path = '' as $engine$
declare
  canonical jsonb;
  col jsonb;
begin
  canonical := private.connect_four_v1_replay(p_state->'history');
  if p_state is distinct from canonical then
    raise exception 'invalid_engine_state' using errcode='22023';
  end if;
  if canonical->>'outcome' <> 'playing' then
    raise exception 'game_over' using errcode='55000';
  end if;
  if p_actor_seat is distinct from (canonical->>'next_seat')::integer then
    raise exception 'not_your_turn' using errcode='42501';
  end if;
  if p_command is null or jsonb_typeof(p_command) <> 'object' then
    raise exception 'invalid_command' using errcode='22023';
  end if;
  col := p_command->'column';
  if col is null or p_command is distinct from jsonb_build_object('column',col)
     or jsonb_typeof(col) <> 'number' or col::text !~ '^[0-6]$' then
    raise exception 'invalid_command' using errcode='22023';
  end if;
  return private.connect_four_v1_replay((canonical->'history') || jsonb_build_array(col));
end $engine$;
revoke all on function private.connect_four_v1_replay(jsonb),
  private.connect_four_v1_apply(jsonb,integer,jsonb) from public, anon, authenticated, service_role;


-- connect_four_v1_ai

create function private.connect_four_v1_ai_score(p_state jsonb,p_seat integer)
returns integer language plpgsql immutable security invoker set search_path='' as $score$
declare
  board integer[];
  score integer := 0;
  mine integer; theirs integer; token integer;
  row0 integer; col0 integer; d integer; k integer;
  rr integer; cc integer;
  dr integer[] := array[0,1,1,1];
  dc integer[] := array[1,0,1,-1];
  weights integer[] := array[0,1,5,25,0];
begin
  -- Internal leaf evaluator receives only canonical playing states from search.
  select array_agg(value::integer order by ord) into board
    from jsonb_array_elements_text(p_state->'board') with ordinality as e(value,ord);
  for row0 in 0..5 loop
    token:=board[row0*7+4];
    if token=p_seat+1 then score:=score+3;
    elsif token=2-p_seat then score:=score-3; end if;
    for col0 in 0..6 loop
      for d in 1..4 loop
        rr:=row0+3*dr[d]; cc:=col0+3*dc[d];
        if rr not between 0 and 5 or cc not between 0 and 6 then continue; end if;
        mine:=0; theirs:=0;
        for k in 0..3 loop
          token:=board[(row0+k*dr[d])*7+col0+k*dc[d]+1];
          if token=p_seat+1 then mine:=mine+1;
          elsif token=2-p_seat then theirs:=theirs+1; end if;
        end loop;
        if theirs=0 then score:=score+weights[mine+1]; end if;
        if mine=0 then score:=score-weights[theirs+1]; end if;
      end loop;
    end loop;
  end loop;
  return score;
end $score$;

create function private.connect_four_v1_ai_search(p_state jsonb,p_seat integer,p_depth integer)
returns integer language plpgsql immutable security invoker set search_path='' as $search$
declare
  turn_seat integer; col integer; child jsonb; value integer;
  best integer;
begin
  -- Root chooses one move, then at most two additional plies.
  if p_depth is null or p_depth not between 0 and 2 then
    raise exception 'invalid_ai_depth' using errcode='22023';
  end if;
  if p_state->>'outcome'='win' then
    return case when (p_state->>'winner_seat')::integer=p_seat
      then 100000+p_depth else -100000-p_depth end;
  elsif p_state->>'outcome'='draw' then return 0;
  end if;
  if p_depth=0 then return private.connect_four_v1_ai_score(p_state,p_seat); end if;
  turn_seat:=(p_state->>'next_seat')::integer;
  foreach col in array array[3,2,4,1,5,0,6] loop
    if p_state->'board'->(35+col) <> '0'::jsonb then continue; end if;
    child:=private.connect_four_v1_replay((p_state->'history')||jsonb_build_array(col));
    value:=private.connect_four_v1_ai_search(child,p_seat,p_depth-1);
    if best is null or (turn_seat=p_seat and value>best)
      or (turn_seat<>p_seat and value<best) then best:=value; end if;
  end loop;
  if best is null then raise exception 'invalid_ai_state' using errcode='22023'; end if;
  return best;
end $search$;

create function private.connect_four_v1_ai_command(p_state jsonb,p_seat integer)
returns jsonb language plpgsql immutable security invoker set search_path='' as $ai$
declare
  canonical jsonb; child jsonb; col integer; value integer;
  best integer; best_col integer;
begin
  canonical:=private.connect_four_v1_replay(p_state->'history');
  if p_state is distinct from canonical then raise exception 'invalid_engine_state' using errcode='22023'; end if;
  if canonical->>'outcome'<>'playing' then raise exception 'game_over' using errcode='55000'; end if;
  if p_seat is distinct from (canonical->>'next_seat')::integer then
    raise exception 'not_your_turn' using errcode='42501';
  end if;
  foreach col in array array[3,2,4,1,5,0,6] loop
    if canonical->'board'->(35+col) <> '0'::jsonb then continue; end if;
    child:=private.connect_four_v1_apply(canonical,p_seat,jsonb_build_object('column',col));
    value:=private.connect_four_v1_ai_search(child,p_seat,2);
    if best is null or value>best then best:=value; best_col:=col; end if;
    -- Immediate win is the maximum possible value; preserve deterministic tie order.
    exit when best=100002;
  end loop;
  if best_col is null then raise exception 'invalid_ai_state' using errcode='22023'; end if;
  return jsonb_build_object('column',best_col);
end $ai$;
revoke all on function private.connect_four_v1_ai_score(jsonb,integer),
  private.connect_four_v1_ai_search(jsonb,integer,integer),
  private.connect_four_v1_ai_command(jsonb,integer) from public,anon,authenticated,service_role;


-- match_engine_pin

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


-- match_lifecycle

alter table public.matches alter column active_seat drop not null;
alter table public.matches add constraint legacy_match_active_seat_required
  check (engine_id is not null or active_seat is not null);

create function private.enforce_match_lifecycle()
returns trigger language plpgsql security invoker set search_path='' as $lifecycle$
declare
  canonical jsonb;
  expected_state jsonb;
begin
  if new.engine_id is null then return new; end if;
  -- The existing pin trigger separately validates initial activation and pin identity.
  canonical := private.connect_four_v1_replay(new.public_state->'history');
  if canonical is distinct from new.public_state then
    raise exception 'noncanonical_match_state' using errcode='55000';
  end if;
  if new.status='active' then
    if canonical->>'outcome' <> 'playing'
       or new.active_seat is distinct from (canonical->>'next_seat')::integer then
      raise exception 'invalid_active_turn' using errcode='55000';
    end if;
  elsif new.status='completed' then
    if canonical->>'outcome' not in ('win','draw') or new.active_seat is not null then
      raise exception 'invalid_completed_match' using errcode='55000';
    end if;
  elsif new.status='cancelled' then
    if canonical->>'outcome' <> 'playing' or new.active_seat is not null then
      raise exception 'invalid_cancelled_match' using errcode='55000';
    end if;
  else
    raise exception 'invalid_pinned_status' using errcode='55000';
  end if;

  if old.engine_id is null then return new; end if;
  if new.creator_id is distinct from old.creator_id then
    raise exception 'immutable_match_creator' using errcode='55000';
  end if;
  -- Metadata-only updates may not advance the game version. Terminal state is
  -- frozen; neither an old acknowledgement nor an owner fixture may restart it.
  if new.status is not distinct from old.status
     and new.public_state is not distinct from old.public_state
     and new.active_seat is not distinct from old.active_seat
     and new.version is not distinct from old.version then
    return new;
  end if;
  if old.status <> 'active' or new.version is distinct from old.version+1 then
    raise exception 'invalid_lifecycle_transition' using errcode='55000';
  end if;
  if new.status='cancelled' then
    if new.public_state is distinct from old.public_state then
      raise exception 'cancellation_changed_board' using errcode='55000';
    end if;
    return new;
  end if;
  -- A playing/completed transition must be exactly one legal move from the
  -- prior state, not a different canonical history or a multi-move jump.
  expected_state := private.connect_four_v1_apply(old.public_state,old.active_seat,
    jsonb_build_object('column',new.public_state->'history'->-1));
  if expected_state is distinct from new.public_state then
    raise exception 'invalid_match_history_transition' using errcode='55000';
  end if;
  return new;
end $lifecycle$;
revoke all on function private.enforce_match_lifecycle() from public,anon,authenticated,service_role;
create trigger enforce_match_lifecycle before update on public.matches
for each row execute function private.enforce_match_lifecycle();


-- authoritative_actions

create table private.authoritative_action_receipts (
  match_id uuid not null references public.matches(id) on delete cascade,
  actor_id uuid not null references public.profiles(id) on delete cascade,
  action_id uuid not null,
  request_payload jsonb not null,
  acknowledgement jsonb not null,
  created_at timestamptz not null default now(),
  primary key(match_id,actor_id,action_id)
);
alter table private.authoritative_action_receipts enable row level security;
revoke all on private.authoritative_action_receipts from public,anon,authenticated,service_role;

create function private.start_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language plpgsql security invoker set search_path='' as $start$
declare
  actor uuid := auth.uid();
  m public.matches%rowtype;
  req jsonb;
  receipt private.authoritative_action_receipts%rowtype;
  ack jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null or p_action_id is null or p_expected_version is null or p_expected_version<1 then
    raise exception 'invalid_start_request' using errcode='22023';
  end if;
  lock table public.game_restrictions,public.group_members in share mode;
  select * into m from public.matches where id=p_match_id for update;
  if not found or m.creator_id is distinct from actor or not exists(
    select 1 from public.match_players where match_id=p_match_id and seat_index=0
      and user_id=actor and status='active' and not is_ai
  ) then raise exception 'match_access_denied' using errcode='42501'; end if;
  req:=jsonb_build_object('kind','start','expected_version',p_expected_version);
  select * into receipt from private.authoritative_action_receipts
    where match_id=p_match_id and actor_id=actor and action_id=p_action_id;
  if found then
    if receipt.request_payload is distinct from req then raise exception 'action_id_payload_mismatch' using errcode='22023'; end if;
    return receipt.acknowledgement;
  end if;
  perform private.require_match_start_admission(p_match_id,p_expected_version);
  if m.game_id<>'connect_four' or (select count(*) from public.match_players where match_id=p_match_id)<>2 then
    raise exception 'unsupported_engine_roster' using errcode='55000';
  end if;
  update public.matches set engine_id='connect_four',rules_version=1,status='active',
    public_state=private.connect_four_v1_replay('[]'),active_seat=0,version=version+1,updated_at=now()
    where id=p_match_id returning * into m;
  ack:=jsonb_build_object('match_id',m.id,'action_id',p_action_id,'version',m.version,
    'status',m.status,'active_seat',m.active_seat,'engine_id',m.engine_id,'rules_version',m.rules_version,'updated_at',m.updated_at);
  insert into private.authoritative_action_receipts(match_id,actor_id,action_id,request_payload,acknowledgement)
    values(p_match_id,actor,p_action_id,req,ack);
  return ack;
end $start$;

create function private.apply_authoritative_command(p_match_id uuid,p_action_id uuid,p_expected_version integer,p_command jsonb)
returns jsonb language plpgsql security invoker set search_path='' as $move$
declare
  actor uuid := auth.uid();
  m public.matches%rowtype;
  seat integer;
  req jsonb;
  receipt private.authoritative_action_receipts%rowtype;
  ack jsonb;
  state jsonb;
  col jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null or p_action_id is null or p_expected_version is null or p_expected_version<1
     or p_command is null or jsonb_typeof(p_command)<>'object' then
    raise exception 'invalid_command_request' using errcode='22023';
  end if;
  col:=p_command->'column';
  if col is null or p_command is distinct from jsonb_build_object('column',col)
     or jsonb_typeof(col)<>'number' or col::text !~ '^[0-6]$' then
    raise exception 'invalid_command' using errcode='22023';
  end if;
  select * into m from public.matches where id=p_match_id for update;
  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  select seat_index into seat from public.match_players where match_id=p_match_id
    and user_id=actor and status='active' and not is_ai;
  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  if m.engine_id is distinct from 'connect_four' or m.rules_version is distinct from 1 then
    raise exception 'unsupported_engine' using errcode='55000';
  end if;
  req:=jsonb_build_object('kind','command','expected_version',p_expected_version,'command',p_command);
  select * into receipt from private.authoritative_action_receipts
    where match_id=p_match_id and actor_id=actor and action_id=p_action_id;
  if found then
    if receipt.request_payload is distinct from req then raise exception 'action_id_payload_mismatch' using errcode='22023'; end if;
    return receipt.acknowledgement;
  end if;
  if m.status<>'active' then raise exception 'match_not_active' using errcode='55000'; end if;
  if m.version<>p_expected_version then raise exception 'stale_match_version' using errcode='40001'; end if;
  if seat is distinct from m.active_seat then raise exception 'not_your_turn' using errcode='42501'; end if;
  state:=private.connect_four_v1_apply(m.public_state,seat,p_command);
  update public.matches set public_state=state,active_seat=(state->>'next_seat')::integer,
    status=case when state->>'outcome'='playing' then 'active' else 'completed' end,
    version=version+1,updated_at=now() where id=p_match_id returning * into m;
  ack:=jsonb_build_object('match_id',m.id,'action_id',p_action_id,'version',m.version,
    'status',m.status,'active_seat',m.active_seat,'engine_id',m.engine_id,'rules_version',m.rules_version,'updated_at',m.updated_at);
  insert into private.authoritative_action_receipts(match_id,actor_id,action_id,request_payload,acknowledgement)
    values(p_match_id,actor,p_action_id,req,ack);
  return ack;
end $move$;
revoke all on function private.start_authoritative_match(uuid,uuid,integer),
  private.apply_authoritative_command(uuid,uuid,integer,jsonb) from public,anon,authenticated,service_role;


-- authoritative_cancel

create function private.cancel_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language plpgsql security invoker set search_path='' as $cancel$
declare
  actor uuid := auth.uid();
  m public.matches%rowtype;
  req jsonb;
  receipt private.authoritative_action_receipts%rowtype;
  ack jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null or p_action_id is null or p_expected_version is null or p_expected_version<1 then
    raise exception 'invalid_cancel_request' using errcode='22023';
  end if;
  select * into m from public.matches where id=p_match_id for update;
  if not found or m.creator_id is distinct from actor or not exists(
    select 1 from public.match_players where match_id=p_match_id and seat_index=0
      and user_id=actor and status='active' and not is_ai
  ) then raise exception 'match_access_denied' using errcode='42501'; end if;
  if m.engine_id is distinct from 'connect_four' or m.rules_version is distinct from 1 then
    raise exception 'unsupported_engine' using errcode='55000';
  end if;
  req:=jsonb_build_object('kind','cancel','expected_version',p_expected_version);
  select * into receipt from private.authoritative_action_receipts
    where match_id=p_match_id and actor_id=actor and action_id=p_action_id;
  if found then
    if receipt.request_payload is distinct from req then raise exception 'action_id_payload_mismatch' using errcode='22023'; end if;
    return receipt.acknowledgement;
  end if;
  if m.status<>'active' then raise exception 'match_not_active' using errcode='55000'; end if;
  if m.version<>p_expected_version then raise exception 'stale_match_version' using errcode='40001'; end if;
  update public.matches set status='cancelled',active_seat=null,version=version+1,updated_at=now()
    where id=p_match_id returning * into m;
  ack:=jsonb_build_object('match_id',m.id,'action_id',p_action_id,'version',m.version,
    'status',m.status,'active_seat',m.active_seat,'engine_id',m.engine_id,'rules_version',m.rules_version,
    'updated_at',m.updated_at,'action','ended_for_everyone');
  insert into private.authoritative_action_receipts(match_id,actor_id,action_id,request_payload,acknowledgement)
    values(p_match_id,actor,p_action_id,req,ack);
  return ack;
end $cancel$;
revoke all on function private.cancel_authoritative_match(uuid,uuid,integer) from public,anon,authenticated,service_role;


-- authoritative_quit

create table private.authoritative_departures (
  match_id uuid not null references public.matches(id) on delete cascade,
  seat_index integer not null check(seat_index in (0,1)),
  actor_id uuid not null references public.profiles(id),
  action_id uuid not null,
  result_version integer not null check(result_version>=3),
  last_human boolean not null,
  ai_policy_version integer,
  primary key(match_id,seat_index),
  unique(match_id,actor_id),
  unique(match_id,result_version),
  check ((last_human and ai_policy_version is null) or
         (not last_human and ai_policy_version is not null and ai_policy_version=1))
);
alter table private.authoritative_departures enable row level security;
revoke all on private.authoritative_departures from public,anon,authenticated,service_role;

create or replace function private.enforce_match_lifecycle()
returns trigger language plpgsql security invoker set search_path='' as $lifecycle$
declare
  canonical jsonb;
  expected_state jsonb;
begin
  if new.engine_id is null then return new; end if;
  -- The existing pin trigger separately validates initial activation and pin identity.
  canonical := private.connect_four_v1_replay(new.public_state->'history');
  if canonical is distinct from new.public_state then
    raise exception 'noncanonical_match_state' using errcode='55000';
  end if;
  if new.status='active' then
    if canonical->>'outcome' <> 'playing'
       or new.active_seat is distinct from (canonical->>'next_seat')::integer then
      raise exception 'invalid_active_turn' using errcode='55000';
    end if;
  elsif new.status='completed' then
    if canonical->>'outcome' not in ('win','draw') or new.active_seat is not null then
      raise exception 'invalid_completed_match' using errcode='55000';
    end if;
  elsif new.status='cancelled' then
    if canonical->>'outcome' <> 'playing' or new.active_seat is not null then
      raise exception 'invalid_cancelled_match' using errcode='55000';
    end if;
  else
    raise exception 'invalid_pinned_status' using errcode='55000';
  end if;

  if old.engine_id is null then return new; end if;
  if new.creator_id is distinct from old.creator_id then
    raise exception 'immutable_match_creator' using errcode='55000';
  end if;
  -- Metadata-only updates may not advance the game version. Terminal state is
  -- frozen; neither an old acknowledgement nor an owner fixture may restart it.
  if new.status is not distinct from old.status
     and new.public_state is not distinct from old.public_state
     and new.active_seat is not distinct from old.active_seat
     and new.version is not distinct from old.version then
    return new;
  end if;
  if old.status <> 'active' or new.version is distinct from old.version+1 then
    raise exception 'invalid_lifecycle_transition' using errcode='55000';
  end if;
  -- A roster-only transition requires a private departure record for this exact
  -- version, and the corresponding seat must already have been replaced.
  if exists(select 1 from private.authoritative_departures d where d.match_id=old.id and d.result_version=new.version) then
    if new.public_state is distinct from old.public_state or not exists(
      select 1 from private.authoritative_departures d join public.match_players p
        on p.match_id=d.match_id and p.seat_index=d.seat_index
      where d.match_id=old.id and d.result_version=new.version and p.user_id is null and p.is_ai
        and p.ai_tier='intermediate'
        and ((not d.last_human and p.status='active' and new.status='active'
              and new.active_seat is not distinct from old.active_seat
              and exists(select 1 from public.match_players h where h.match_id=old.id and not h.is_ai and h.status='active'))
          or (d.last_human and p.status='quit_replaced_by_ai' and new.status='cancelled' and new.active_seat is null
              and not exists(select 1 from public.match_players h where h.match_id=old.id and not h.is_ai and h.status='active')))
    ) then raise exception 'invalid_departure_transition' using errcode='55000'; end if;
    return new;
  end if;
  if new.status='active' and new.public_state is not distinct from old.public_state then
    raise exception 'roster_version_requires_departure' using errcode='55000';
  end if;
  if new.status='cancelled' then
    if new.public_state is distinct from old.public_state then
      raise exception 'cancellation_changed_board' using errcode='55000';
    end if;
    return new;
  end if;
  -- A playing/completed transition must be exactly one legal move from the
  -- prior state, not a different canonical history or a multi-move jump.
  expected_state := private.connect_four_v1_apply(old.public_state,old.active_seat,
    jsonb_build_object('column',new.public_state->'history'->-1));
  if expected_state is distinct from new.public_state then
    raise exception 'invalid_match_history_transition' using errcode='55000';
  end if;
  return new;
end $lifecycle$;

-- Protect existing pinned seats from reassignment through other update paths.
create function private.guard_authoritative_seat_update()
returns trigger language plpgsql security invoker set search_path='' as $seat$
declare m public.matches%rowtype;
begin
  select * into m from public.matches where id=old.match_id;
  if m.engine_id is null then return new; end if;
  if new is not distinct from old then return new; end if;
  if m.status<>'active' or new.match_id is distinct from old.match_id
     or new.seat_index is distinct from old.seat_index or old.is_ai
     or old.status<>'active' or old.user_id is null or not new.is_ai
     or new.user_id is not null or new.ai_tier is distinct from 'intermediate'
     or not exists(select 1 from private.authoritative_departures d
       where d.match_id=old.match_id and d.seat_index=old.seat_index and d.actor_id=old.user_id
         and d.result_version=m.version+1
         and new.status=case when d.last_human then 'quit_replaced_by_ai' else 'active' end)
  then raise exception 'invalid_authoritative_seat_update' using errcode='55000'; end if;
  return new;
end $seat$;
revoke all on function private.guard_authoritative_seat_update() from public,anon,authenticated,service_role;
create trigger guard_authoritative_seat_update before update on public.match_players
for each row execute function private.guard_authoritative_seat_update();

create function private.quit_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language plpgsql security invoker set search_path='' as $quit$
declare
  actor uuid:=auth.uid();
  m public.matches%rowtype;
  seat integer;
  last_human boolean;
  req jsonb;
  receipt private.authoritative_action_receipts%rowtype;
  ack jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null or p_action_id is null or p_expected_version is null or p_expected_version<1 then
    raise exception 'invalid_quit_request' using errcode='22023'; end if;
  select * into m from public.matches where id=p_match_id for update;
  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  select seat_index into seat from public.match_players where match_id=p_match_id
    and user_id=actor and status='active' and not is_ai;
  req:=jsonb_build_object('kind','quit','expected_version',p_expected_version);
  if not found then
    -- A departed actor may retrieve only their own quit acknowledgement.
    if not exists(select 1 from private.authoritative_departures where match_id=p_match_id
      and actor_id=actor and action_id=p_action_id) then
      raise exception 'match_access_denied' using errcode='42501'; end if;
    select * into receipt from private.authoritative_action_receipts where match_id=p_match_id
      and actor_id=actor and action_id=p_action_id;
    if not found or receipt.request_payload->>'kind' is distinct from 'quit' then
      raise exception 'match_access_denied' using errcode='42501'; end if;
    if receipt.request_payload is distinct from req then
      raise exception 'action_id_payload_mismatch' using errcode='22023'; end if;
    return receipt.acknowledgement;
  end if;
  if m.engine_id is distinct from 'connect_four' or m.rules_version is distinct from 1 then
    raise exception 'unsupported_engine' using errcode='55000'; end if;
  select * into receipt from private.authoritative_action_receipts where match_id=p_match_id
    and actor_id=actor and action_id=p_action_id;
  if found then
    if receipt.request_payload is distinct from req then
      raise exception 'action_id_payload_mismatch' using errcode='22023'; end if;
    return receipt.acknowledgement;
  end if;
  if m.status<>'active' then raise exception 'match_not_active' using errcode='55000'; end if;
  if m.version<>p_expected_version then raise exception 'stale_match_version' using errcode='40001'; end if;
  last_human:=not exists(select 1 from public.match_players where match_id=p_match_id
    and seat_index<>seat and not is_ai and status='active');
  insert into private.authoritative_departures(match_id,seat_index,actor_id,action_id,result_version,last_human,ai_policy_version)
    values(p_match_id,seat,actor,p_action_id,m.version+1,last_human,case when last_human then null else 1 end);
  update public.match_players set user_id=null,is_ai=true,ai_tier='intermediate',
    status=case when last_human then 'quit_replaced_by_ai' else 'active' end
    where match_id=p_match_id and seat_index=seat;
  update public.matches set status=case when last_human then 'cancelled' else 'active' end,
    active_seat=case when last_human then null else m.active_seat end,
    version=version+1,updated_at=now() where id=p_match_id returning * into m;
  ack:=jsonb_build_object('match_id',m.id,'action_id',p_action_id,'version',m.version,
    'status',m.status,'active_seat',m.active_seat,'seat_index',seat,'updated_at',m.updated_at,
    'ai_policy_version',case when last_human then null else 1 end,
    'action',case when last_human then 'last_human_departed' else 'replaced_with_intermediate_ai' end);
  insert into private.authoritative_action_receipts(match_id,actor_id,action_id,request_payload,acknowledgement)
    values(p_match_id,actor,p_action_id,req,ack);
  return ack;
end $quit$;
revoke all on function private.quit_authoritative_match(uuid,uuid,integer) from public,anon,authenticated,service_role;


-- authoritative_ai_turns


create table private.authoritative_ai_jobs (
  match_id uuid primary key references public.matches(id) on delete cascade,
  expected_version integer not null check (expected_version >= 3),
  queued_at timestamptz not null default clock_timestamp()
);
create index authoritative_ai_jobs_order on private.authoritative_ai_jobs(queued_at, match_id);

create table private.authoritative_ai_receipts (
  match_id uuid not null references public.matches(id) on delete cascade,
  expected_version integer not null check (expected_version >= 3),
  acknowledgement jsonb not null,
  primary key (match_id, expected_version)
);
alter table private.authoritative_ai_jobs enable row level security;
alter table private.authoritative_ai_receipts enable row level security;

-- The departure ledger pins the policy independently of the engine rules.
create view private.authoritative_ai_turns with (security_invoker=true) as
select m.id as match_id, m.version, p.seat_index, d.ai_policy_version
from public.matches m
join public.match_players p on p.match_id=m.id and p.seat_index=m.active_seat
join private.authoritative_departures d on d.match_id=m.id and d.seat_index=p.seat_index
where m.status='active' and m.engine_id='connect_four' and m.rules_version=1
  and p.status='active' and p.is_ai and p.user_id is null and p.ai_tier='intermediate'
  and not d.last_human and d.ai_policy_version=1 and d.result_version<=m.version
  and exists (
    select 1 from public.match_players h
    where h.match_id=m.id and h.status='active' and not h.is_ai and h.user_id is not null
  );

revoke all on private.authoritative_ai_jobs,private.authoritative_ai_receipts,
  private.authoritative_ai_turns from public,anon,authenticated,service_role;

create function private.schedule_authoritative_ai_turn()
returns trigger language plpgsql security invoker set search_path='' as $schedule$
begin
  if new.engine_id is null or new.version is not distinct from old.version then return null; end if;
  delete from private.authoritative_ai_jobs where match_id=new.id;
  insert into private.authoritative_ai_jobs(match_id,expected_version)
    select match_id,version from private.authoritative_ai_turns where match_id=new.id;
  return null;
end $schedule$;

create trigger schedule_authoritative_ai_turn after update on public.matches
for each row execute function private.schedule_authoritative_ai_turn();

-- Backfill already-substituted matches in the same transaction as trigger installation.
insert into private.authoritative_ai_jobs(match_id,expected_version)
  select match_id,version from private.authoritative_ai_turns;

create function private.execute_authoritative_ai_turn(p_match_id uuid,p_expected_version integer)
returns jsonb language plpgsql security invoker set search_path='' as $execute$
declare
  m public.matches%rowtype;
  turn private.authoritative_ai_turns%rowtype;
  command jsonb;
  state jsonb;
  ack jsonb;
begin
  if p_match_id is null or p_expected_version is null or p_expected_version<3 then
    raise exception 'invalid_ai_turn_request' using errcode='22023';
  end if;
  select * into m from public.matches where id=p_match_id for update;
  if not found then return null; end if;

  select acknowledgement into ack from private.authoritative_ai_receipts
    where match_id=p_match_id and expected_version=p_expected_version;
  if found then return ack; end if;
  if m.version<>p_expected_version or not exists (
    select 1 from private.authoritative_ai_jobs
    where match_id=p_match_id and expected_version=p_expected_version
  ) then return null; end if;

  select * into turn from private.authoritative_ai_turns
    where match_id=p_match_id and version=p_expected_version;
  if not found then return null; end if;

  command:=private.connect_four_v1_ai_command(m.public_state,turn.seat_index);
  state:=private.connect_four_v1_apply(m.public_state,turn.seat_index,command);
  update public.matches set public_state=state,active_seat=(state->>'next_seat')::integer,
    status=case when state->>'outcome'='playing' then 'active' else 'completed' end,
    version=version+1,updated_at=now() where id=p_match_id returning * into m;

  ack:=jsonb_build_object('match_id',m.id,'expected_version',p_expected_version,
    'version',m.version,'status',m.status,'active_seat',m.active_seat,'engine_id',m.engine_id,
    'rules_version',m.rules_version,'seat_index',turn.seat_index,
    'ai_policy_version',turn.ai_policy_version,'command',command,'updated_at',m.updated_at);
  insert into private.authoritative_ai_receipts(match_id,expected_version,acknowledgement)
    values (p_match_id,p_expected_version,ack);
  return ack;
end $execute$;

-- Poll one turn per transaction. Every path takes the match lock before
-- touching queue rows. An interrupted transaction leaves the job available.
create function private.process_next_authoritative_ai_turn()
returns jsonb language plpgsql security invoker set search_path='' as $worker$
declare
  job private.authoritative_ai_jobs%rowtype;
begin
  select j.* into job from private.authoritative_ai_jobs j
    join public.matches m on m.id=j.match_id and m.version=j.expected_version
    order by j.queued_at,j.match_id limit 1 for update of m skip locked;
  if not found then return null; end if;
  return private.execute_authoritative_ai_turn(job.match_id,job.expected_version);
end $worker$;

revoke all on function private.schedule_authoritative_ai_turn(),
  private.execute_authoritative_ai_turn(uuid,integer),
  private.process_next_authoritative_ai_turn() from public,anon,authenticated,service_role;


-- authoritative_ai_worker_access


-- A scheduler needs only to know whether it processed a turn. Keep job
-- identities, command details, retry receipts and all DML inside the boundary.
create function private.poll_authoritative_ai_worker()
returns boolean
language sql volatile security definer set search_path=''
as $worker$
  select private.process_next_authoritative_ai_turn() is not null
$worker$;

revoke all on function private.poll_authoritative_ai_worker()
  from public,anon,authenticated,service_role;
grant usage on schema private to amuslate_ai_worker;
grant execute on function private.poll_authoritative_ai_worker() to amuslate_ai_worker;


-- account_erasure


-- These opaque account IDs keep historical creator and departure references
-- intact. Names, credentials and active authorization live elsewhere.
create table private.account_identities (
  id uuid primary key,
  retired_at timestamptz
);
alter table private.account_identities enable row level security;
revoke all on private.account_identities from public,anon,authenticated,service_role;

-- The trigger installation and backfill need one stable profile population.
lock table public.profiles in share row exclusive mode;
insert into private.account_identities(id) select id from public.profiles;
alter table public.matches drop constraint matches_creator_id_fkey,
  add constraint matches_creator_id_fkey foreign key (creator_id) references private.account_identities(id);
alter table private.authoritative_departures drop constraint authoritative_departures_actor_id_fkey,
  add constraint authoritative_departures_actor_id_fkey foreign key (actor_id) references private.account_identities(id),
  alter column action_id drop not null,
  add column reason text not null default 'quit',
  add constraint authoritative_departures_reason_action_check
    check ((reason='quit' and action_id is not null) or (reason='account_deleted' and action_id is null));

-- Lookups and cascades during erasure start from the account, rather than match.
create index account_erasure_match_players on public.match_players(user_id) where user_id is not null;
create index account_erasure_match_creators on public.matches(creator_id);
create index account_erasure_creation_invitees
  on private.match_creation_receipts using gin ((request->'invitees') jsonb_path_ops);

alter table public.match_players
  drop constraint match_players_status_check,
  drop constraint match_players_ai_or_user_chk,
  add constraint match_players_status_check
    check (status in ('invited','active','quit_replaced_by_ai','account_deleted')),
  add constraint match_players_ai_or_user_chk check (
    (status='account_deleted' and not is_ai and user_id is null and ai_tier is null)
    or (status<>'account_deleted' and ((is_ai and ai_tier is not null) or (not is_ai and user_id is not null)))
  );

create function private.require_live_account(p_id uuid)
returns void language plpgsql security invoker set search_path='' as $live$
begin
  -- SHARE conflicts with the erasure row update. Foreign key KEY SHARE locks
  -- taken by match actions remain compatible with erasure's NO KEY UPDATE.
  perform 1 from private.account_identities where id=p_id and retired_at is null for share;
  if not found then raise exception 'account_unavailable' using errcode='42501'; end if;
end $live$;

create function private.register_account_identity()
returns trigger language plpgsql security definer set search_path='' as $register$
begin
  -- Serialize new profile creation against deletion of the Auth parent.
  perform 1 from auth.users where id=new.id for key share;
  if not found then raise exception 'account_unavailable' using errcode='42501'; end if;
  insert into private.account_identities(id) values (new.id) on conflict (id) do nothing;
  perform private.require_live_account(new.id);
  return new;
end $register$;
create trigger register_account_identity before insert on public.profiles
for each row execute function private.register_account_identity();

-- Check new ownership at the table boundary so a concurrent invitation or
-- device claim cannot introduce a dependency after erasure finds its rows.
create function private.guard_match_creator_account()
returns trigger language plpgsql security invoker set search_path='' as $creator$
begin
  if tg_op='INSERT' or new.creator_id is distinct from old.creator_id then
    perform private.require_live_account(new.creator_id);
  end if;
  return new;
end $creator$;
create trigger guard_match_creator_account before insert or update of creator_id on public.matches
for each row execute function private.guard_match_creator_account();

create function private.guard_match_player_account()
returns trigger language plpgsql security invoker set search_path='' as $player$
begin
  if new.user_id is not null and (tg_op='INSERT' or new.user_id is distinct from old.user_id) then
    perform private.require_live_account(new.user_id);
  end if;
  return new;
end $player$;
create trigger guard_match_player_account before insert or update of user_id on public.match_players
for each row execute function private.guard_match_player_account();

create function private.guard_device_owner_account()
returns trigger language plpgsql security invoker set search_path='' as $device$
begin
  if new.owner_id is not null and (tg_op='INSERT' or new.owner_id is distinct from old.owner_id) then
    perform private.require_live_account(new.owner_id);
  end if;
  return new;
end $device$;
create trigger guard_device_owner_account before insert or update of owner_id on public.devices
for each row execute function private.guard_device_owner_account();

-- Terminal games retain their original seat numbers and canonical outcomes.
-- Only a retired account can be replaced by an empty historical seat.
create or replace function private.guard_authoritative_seat_update()
returns trigger language plpgsql security invoker set search_path='' as $seat$
declare m public.matches%rowtype;
begin
  select * into m from public.matches where id=old.match_id;
  if m.engine_id is null then return new; end if;
  if new is not distinct from old then return new; end if;
  if m.status in ('completed','cancelled') and new.status='account_deleted'
     and new.match_id=old.match_id and new.seat_index=old.seat_index
     and not old.is_ai and not new.is_ai and new.user_id is null and new.ai_tier is null
     and exists(select 1 from private.account_identities a where a.id=old.user_id and a.retired_at is not null)
  then return new; end if;
  if m.status<>'active' or new.match_id is distinct from old.match_id
     or new.seat_index is distinct from old.seat_index or old.is_ai
     or old.status<>'active' or old.user_id is null or not new.is_ai
     or new.user_id is not null or new.ai_tier is distinct from 'intermediate'
     or not exists(select 1 from private.authoritative_departures d
       where d.match_id=old.match_id and d.seat_index=old.seat_index and d.actor_id=old.user_id
         and d.result_version=m.version+1
         and new.status=case when d.last_human then 'quit_replaced_by_ai' else 'active' end)
  then raise exception 'invalid_authoritative_seat_update' using errcode='55000'; end if;
  return new;
end $seat$;

-- The authenticated quit entry point supplies auth.uid(). A trusted account
-- lifecycle caller can use the same transition without creating a player receipt.
create function private.depart_authoritative_match(
  actor uuid,p_match_id uuid,p_action_id uuid,p_expected_version integer,p_reason text
)
returns jsonb language plpgsql security invoker set search_path='' as $quit$
declare
  m public.matches%rowtype;
  seat integer;
  last_human boolean;
  req jsonb;
  receipt private.authoritative_action_receipts%rowtype;
  ack jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null or p_expected_version is null or p_expected_version<1
     or (((p_reason='quit' and p_action_id is not null)
       or (p_reason='account_deleted' and p_action_id is null)) is not true) then
    raise exception 'invalid_quit_request' using errcode='22023'; end if;
  select * into m from public.matches where id=p_match_id for update;
  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  select seat_index into seat from public.match_players where match_id=p_match_id
    and user_id=actor and status='active' and not is_ai;
  req:=jsonb_build_object('kind','quit','expected_version',p_expected_version);
  if not found then
    -- A departed actor may retrieve only their own quit acknowledgement.
    if p_reason<>'quit' or not exists(select 1 from private.authoritative_departures where match_id=p_match_id
      and actor_id=actor and action_id=p_action_id) then
      raise exception 'match_access_denied' using errcode='42501'; end if;
    select * into receipt from private.authoritative_action_receipts where match_id=p_match_id
      and actor_id=actor and action_id=p_action_id;
    if not found or receipt.request_payload->>'kind' is distinct from 'quit' then
      raise exception 'match_access_denied' using errcode='42501'; end if;
    if receipt.request_payload is distinct from req then
      raise exception 'action_id_payload_mismatch' using errcode='22023'; end if;
    return receipt.acknowledgement;
  end if;
  if m.engine_id is distinct from 'connect_four' or m.rules_version is distinct from 1 then
    raise exception 'unsupported_engine' using errcode='55000'; end if;
  select * into receipt from private.authoritative_action_receipts where match_id=p_match_id
    and actor_id=actor and action_id=p_action_id;
  if found then
    if receipt.request_payload is distinct from req then
      raise exception 'action_id_payload_mismatch' using errcode='22023'; end if;
    return receipt.acknowledgement;
  end if;
  if m.status<>'active' then raise exception 'match_not_active' using errcode='55000'; end if;
  if m.version<>p_expected_version then raise exception 'stale_match_version' using errcode='40001'; end if;
  last_human:=not exists(select 1 from public.match_players where match_id=p_match_id
    and seat_index<>seat and not is_ai and status='active');
  insert into private.authoritative_departures(match_id,seat_index,actor_id,action_id,reason,
    result_version,last_human,ai_policy_version)
    values(p_match_id,seat,actor,p_action_id,p_reason,m.version+1,last_human,
      case when last_human then null else 1 end);
  update public.match_players set user_id=null,is_ai=true,ai_tier='intermediate',
    status=case when last_human then 'quit_replaced_by_ai' else 'active' end
    where match_id=p_match_id and seat_index=seat;
  update public.matches set status=case when last_human then 'cancelled' else 'active' end,
    active_seat=case when last_human then null else m.active_seat end,
    version=version+1,updated_at=now() where id=p_match_id returning * into m;
  ack:=jsonb_build_object('match_id',m.id,'action_id',p_action_id,'version',m.version,
    'status',m.status,'active_seat',m.active_seat,'seat_index',seat,'updated_at',m.updated_at,
    'ai_policy_version',case when last_human then null else 1 end,
    'action',case when last_human then 'last_human_departed' else 'replaced_with_intermediate_ai' end);
  if p_reason='quit' then
    insert into private.authoritative_action_receipts(match_id,actor_id,action_id,request_payload,acknowledgement)
      values(p_match_id,actor,p_action_id,req,ack);
  end if;
  return ack;
end $quit$;

create or replace function private.quit_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language sql volatile security invoker set search_path='' as $quit$
  select private.depart_authoritative_match(auth.uid(),p_match_id,p_action_id,p_expected_version,'quit')
$quit$;

revoke all on function private.depart_authoritative_match(uuid,uuid,uuid,integer,text),
  private.quit_authoritative_match(uuid,uuid,integer) from public,anon,authenticated,service_role;

create function private.require_account_erasure_before_profile_delete()
returns trigger language plpgsql security invoker set search_path='' as $guard$
begin
  if not exists(select 1 from private.account_identities a where a.id=old.id and a.retired_at is not null) then
    raise exception 'profile_requires_auth_account_erasure' using errcode='55000';
  end if;
  return old;
end $guard$;
create trigger require_account_erasure_before_profile_delete before delete on public.profiles
for each row execute function private.require_account_erasure_before_profile_delete();

create function private.erase_account_before_auth_delete()
returns trigger language plpgsql security definer set search_path='' as $erase$
declare
  m public.matches%rowtype;
  owned_device uuid;
begin
  -- Admission/start lock these tables before the match. Profile cascades
  -- also write them, so reserve the necessary modes before locking matches.
  lock table public.game_restrictions,public.group_members in row exclusive mode;

  insert into private.account_identities(id) values (old.id) on conflict (id) do nothing;
  update private.account_identities set retired_at=coalesce(retired_at,clock_timestamp()) where id=old.id;

  for m in
    select matches.* from public.matches
    where (creator_id=old.id and status='pending') or id in (
      select p.match_id from public.match_players p where p.user_id=old.id
    )
    order by id for update
  loop
    if m.engine_id is not null and m.status='active' and exists (
      select 1 from public.match_players p where p.match_id=m.id and p.user_id=old.id
    ) then
      perform private.depart_authoritative_match(old.id,m.id,null,m.version,'account_deleted');
    else
      -- A damaged pending roster cannot start. Legacy active matches use
      -- client state and have no authoritative AI path, so close them as well.
      if m.engine_id is null and m.status in ('pending','active') then
        update public.matches set status='cancelled',version=version+1,updated_at=now()
          where id=m.id;
      end if;
      update public.match_players set user_id=null,is_ai=false,ai_tier=null,status='account_deleted'
        where match_id=m.id and user_id=old.id;
    end if;
  end loop;

  -- Reserve existing action IDs but strip invitee IDs from other users' receipts.
  update private.match_creation_receipts set request=request-'invitees'
    where request->'invitees' @> jsonb_build_array(old.id);

  -- Keep unpaired hardware inventory. Discard enrollment secrets, consent,
  -- lost-device requests and location data before a future owner can pair.
  for owned_device in select id from public.devices where owner_id=old.id order by id for update
  loop
    update public.devices set owner_id=null,friendly_name='Unpaired Amuslate',
      claim_code_hash=null,credential_hash=null,credential_issued_at=null,
      location_tracking_enabled=false,is_lost=false,request_location_next_wake=false,
      last_resolved_zone=null,last_seen_at=null,last_location_lat=null,last_location_lon=null,
      last_location_accuracy_m=null,last_location_confidence=null,last_location_provider=null,
      last_location_observed_at=null,candidate_location_lat=null,candidate_location_lon=null,
      candidate_location_count=0,candidate_location_last_seen_at=null
      where id=owned_device;
    delete from public.device_checkins where device_id=owned_device;
  end loop;
  -- The Auth FK deletes the profile, cascading actor-owned receipts, messages,
  -- private states, normalized locations and outbox rows in this transaction.
  return old;
end $erase$;

create trigger erase_account_before_auth_delete before delete on auth.users
for each row execute function private.erase_account_before_auth_delete();

revoke all on function private.require_live_account(uuid),private.register_account_identity(),
  private.guard_match_creator_account(),private.guard_match_player_account(),private.guard_device_owner_account(),
  private.require_account_erasure_before_profile_delete(),private.erase_account_before_auth_delete()
  from public,anon,authenticated,service_role;


-- authoritative_multiplayer_api


-- Preserve legacy lobby/table reads. Pinned state is served through
-- membership-filtered projections without creator or player account IDs.
alter policy matches_select_policy on public.matches
  using (engine_id is null and ((select private.is_admin()) or (select private.is_match_participant(id))));
alter policy match_players_select_policy on public.match_players
  using (exists (
    select 1 from public.matches m where m.id=match_players.match_id and m.engine_id is null
  ));

create function public.start_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language sql volatile security definer set search_path=''
as $$ select private.start_authoritative_match(p_match_id,p_action_id,p_expected_version) $$;

create function public.apply_authoritative_command(
  p_match_id uuid,p_action_id uuid,p_expected_version integer,p_command jsonb
)
returns jsonb language sql volatile security definer set search_path=''
as $$ select private.apply_authoritative_command(p_match_id,p_action_id,p_expected_version,p_command) $$;

create function public.quit_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language sql volatile security definer set search_path=''
as $$ select private.quit_authoritative_match(p_match_id,p_action_id,p_expected_version) $$;

create function public.cancel_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language sql volatile security definer set search_path=''
as $$ select private.cancel_authoritative_match(p_match_id,p_action_id,p_expected_version) $$;

create function private.get_authoritative_match_seats(p_match_id uuid)
returns jsonb language sql stable security invoker set search_path='' as $seats$
  select jsonb_agg(jsonb_build_object(
    'seat_index',p.seat_index,'status',p.status,'is_ai',p.is_ai and p.status='active',
    'ai_tier',case when p.status='active' then p.ai_tier end,
    'display_name',(case when p.is_ai and p.status='active' then 'AI ' else 'Player ' end)
      || (p.seat_index+1)::text
  ) order by p.seat_index)
  from public.match_players p where p.match_id=p_match_id
$seats$;

create function public.get_authoritative_match(p_match_id uuid)
returns jsonb language plpgsql stable security definer set search_path='' as $snapshot$
declare
  actor uuid:=auth.uid();
  snapshot jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null then raise exception 'invalid_match_id' using errcode='22023'; end if;

  select jsonb_build_object(
    'match_id',m.id,'game_id',m.game_id,'game_mode',m.game_mode,'engine_id',m.engine_id,
    'rules_version',m.rules_version,'status',m.status,'version',m.version,
    'active_seat',m.active_seat,'your_seat',own.seat_index,'updated_at',m.updated_at,
    'can_cancel',m.status='active' and m.creator_id=actor and own.seat_index=0,
    'public_state',m.public_state,
    'seats',private.get_authoritative_match_seats(m.id)
  ) into snapshot
  from public.matches m
  join public.match_players own on own.match_id=m.id
  where m.id=p_match_id and m.engine_id is not null
    and own.user_id=actor and own.status='active' and not own.is_ai;

  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  return snapshot;
end $snapshot$;

create function public.list_authoritative_matches(
  p_limit integer default 20,p_before_created_at timestamptz default null,p_before_match_id uuid default null
)
returns jsonb language plpgsql stable security definer set search_path='' as $listing$
declare
  actor uuid:=auth.uid();
  matches jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_limit is null or p_limit not between 1 and 50
     or (p_before_created_at is null)<>(p_before_match_id is null) then
    raise exception 'invalid_match_page' using errcode='22023';
  end if;

  select coalesce(jsonb_agg(page order by page.created_at desc,page.match_id desc),'[]'::jsonb) into matches
  from (
    select m.id as match_id,m.game_id,m.status,m.version,m.active_seat,own.seat_index as your_seat,
      m.created_at,m.updated_at
    from public.match_players own
    join public.matches m on m.id=own.match_id
    where own.user_id=actor and own.status='active' and not own.is_ai and m.engine_id is not null
      and (p_before_match_id is null or (m.created_at,m.id)<(p_before_created_at,p_before_match_id))
    order by m.created_at desc,m.id desc limit p_limit
  ) page;
  return matches;
end $listing$;

revoke all on function public.start_authoritative_match(uuid,uuid,integer),
  public.apply_authoritative_command(uuid,uuid,integer,jsonb),public.quit_authoritative_match(uuid,uuid,integer),
  public.cancel_authoritative_match(uuid,uuid,integer),public.get_authoritative_match(uuid),
  public.list_authoritative_matches(integer,timestamptz,uuid)
  from public,anon,authenticated,service_role,amuslate_ai_worker;
revoke all on function private.get_authoritative_match_seats(uuid)
  from public,anon,authenticated,service_role,amuslate_ai_worker;
-- Public API activation requires a separate reviewed grant step.


-- account_profiles


-- Names compare case-insensitively across languages and canonical Unicode
-- forms, while accented and unaccented names remain distinct.
create collation private.caseless_display_name (
  provider=icu, locale='und-u-ks-level2', deterministic=false
);

create table private.account_details (
  account_id uuid primary key references public.profiles(id) on delete cascade,
  first_name text not null check (
    char_length(first_name) between 1 and 48 and first_name=btrim(first_name) and first_name !~ '[[:cntrl:]]'
  ),
  last_name text not null check (
    char_length(last_name) between 1 and 48 and last_name=btrim(last_name) and last_name !~ '[[:cntrl:]]'
  ),
  username text not null check (username collate pg_catalog."C" ~ '^[A-Za-z][A-Za-z0-9_]{2,23}$'),
  display_preference text not null default 'username' check (display_preference in ('username','first_name'))
);
create unique index account_details_username_unique on private.account_details(lower(username collate pg_catalog."C"));
alter table private.account_details enable row level security;
revoke all on private.account_details from public,anon,authenticated,service_role,amuslate_ai_worker;

-- A private display label in a legacy profile may itself be a real name.
-- Other clients find registered players via exact username lookup.
alter policy profiles_select_policy on public.profiles using (id=(select auth.uid()));
revoke insert (id,display_name,stay_logged_in_default), update (display_name)
  on public.profiles from public,anon,authenticated;

create function private.has_application_profile()
returns boolean language sql stable security definer set search_path='' as $profile$
  select exists(select 1 from public.profiles where id=(select auth.uid()))
$profile$;
revoke all on function private.has_application_profile() from public,anon,authenticated,service_role;
grant execute on function private.has_application_profile() to authenticated;
alter policy games_select_policy on public.games
  using ((select private.has_application_profile()) and (is_active or (select private.is_admin())));

create function public.get_my_account()
returns jsonb language plpgsql stable security definer set search_path='' as $get$
declare
  actor uuid:=auth.uid();
  details jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  select jsonb_build_object('account_id',a.account_id,'first_name',a.first_name,'last_name',a.last_name,
    'username',a.username,'display_preference',a.display_preference,
    'stay_logged_in_default',p.stay_logged_in_default)
    into details
    from private.account_details a join public.profiles p on p.id=a.account_id
    where a.account_id=actor;
  return details;
end $get$;

create function public.register_player_account(
  p_first_name text,p_last_name text,p_username text,p_display_preference text default 'username'
)
returns jsonb language plpgsql security definer set search_path='' as $register$
declare
  actor uuid:=auth.uid();
  first_name text:=normalize(btrim(p_first_name));
  last_name text:=normalize(btrim(p_last_name));
  details private.account_details%rowtype;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if first_name is null or last_name is null or p_username is null or p_display_preference is null
     or char_length(first_name) not between 1 and 48 or char_length(last_name) not between 1 and 48
     or first_name ~ '[[:cntrl:]]' or last_name ~ '[[:cntrl:]]'
     or p_username collate pg_catalog."C" !~ '^[A-Za-z][A-Za-z0-9_]{2,23}$'
     or p_display_preference not in ('username','first_name')
  then raise exception 'invalid_account_details' using errcode='22023'; end if;

  perform public.activate_beta_identity();
  p_username:='beta_'||left(replace(actor::text,'-',''),19);
  -- Legacy profiles can complete enrollment without changing their ID or role.
  -- The internal legacy display_name field is not used to render new accounts.
  insert into public.profiles(id,display_name) values (actor,'account:'||gen_random_uuid()::text)
    on conflict (id) do nothing;
  insert into private.account_details(account_id,first_name,last_name,username,display_preference)
    values (actor,first_name,last_name,p_username,p_display_preference) on conflict (account_id) do nothing;
  select * into details from private.account_details where account_id=actor;
  if (details.first_name,details.last_name,details.username,details.display_preference)
     is distinct from (first_name,last_name,p_username,p_display_preference)
  then raise exception 'account_already_registered' using errcode='22023'; end if;
  return public.get_my_account();
end $register$;

create function public.set_my_display_preference(p_display_preference text)
returns jsonb language plpgsql security definer set search_path='' as $preference$
declare actor uuid:=auth.uid();
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_display_preference is null or p_display_preference not in ('username','first_name') then
    raise exception 'invalid_display_preference' using errcode='22023';
  end if;
  update private.account_details set display_preference=p_display_preference where account_id=actor;
  if not found then raise exception 'account_unavailable' using errcode='42501'; end if;
  return public.get_my_account();
end $preference$;

create function public.find_player_by_username(p_username text)
returns jsonb language plpgsql stable security definer set search_path='' as $directory$
declare
  actor uuid:=auth.uid();
  player jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if not exists(select 1 from private.account_details where account_id=actor) then
    raise exception 'account_unavailable' using errcode='42501';
  end if;
  if p_username is null or p_username collate pg_catalog."C" !~ '^[A-Za-z][A-Za-z0-9_]{2,23}$' then
    raise exception 'invalid_username' using errcode='22023';
  end if;
  select jsonb_build_object('account_id',a.account_id,'username',a.username) into player
  from private.account_details a where lower(a.username collate pg_catalog."C")=lower(p_username collate pg_catalog."C");
  return player;
end $directory$;

-- Escalate first-name collisions to full names. If any display labels still
-- collide, use their owner's unique username. Propagate that choice when
-- the username would collide with another player's proposed label.
create or replace function private.get_authoritative_match_seats(p_match_id uuid)
returns jsonb language sql stable security invoker set search_path='' as $seats$
  with recursive seats as (
    select p.seat_index,p.status,p.is_ai and p.status='active' as active_ai,p.ai_tier,
      a.username,a.first_name,a.last_name,a.display_preference,
      (case when p.is_ai and p.status='active' then 'AI ' else 'Player ' end) || (p.seat_index+1)::text as placeholder
    from public.match_players p
    left join private.account_details a on a.account_id=p.user_id and not p.is_ai and p.status='active'
    where p.match_id=p_match_id
  ), preferred as (
    select s.*,
      case when s.display_preference='first_name' then
        case when exists (
          select 1 from seats r where r.seat_index<>s.seat_index and r.display_preference='first_name'
            and r.first_name collate private.caseless_display_name=s.first_name
        ) then s.first_name||' '||s.last_name else s.first_name end
      else coalesce(s.username,s.placeholder) end as label
    from seats s
  ), fallback(seat_index) as (
    select p.seat_index from preferred p where p.username is not null and p.label<>p.username and exists (
      select 1 from preferred r where r.seat_index<>p.seat_index
        and r.label collate private.caseless_display_name=p.label
    )
    union
    select p.seat_index from fallback f
    join preferred changed on changed.seat_index=f.seat_index
    join preferred p on p.seat_index<>changed.seat_index
      and p.label collate private.caseless_display_name=changed.username
    where p.username is not null and p.label<>p.username
  )
  select jsonb_agg(jsonb_build_object(
    'seat_index',p.seat_index,'status',p.status,'is_ai',p.active_ai,
    'ai_tier',case when p.active_ai then p.ai_tier end,
    'display_name',case when f.seat_index is null then p.label else p.username end
  ) order by p.seat_index)
  from preferred p left join fallback f on f.seat_index=p.seat_index
$seats$;

revoke all on function public.get_my_account(),public.register_player_account(text,text,text,text),
  public.set_my_display_preference(text),public.find_player_by_username(text)
  from public,anon,authenticated,service_role,amuslate_ai_worker;


-- device_location_consent


alter table public.devices add column location_request_version bigint not null default 1;
create function private.advance_location_request_version()
returns trigger language plpgsql security invoker set search_path='' as $generation$
begin
  if (old.owner_id,old.location_tracking_enabled,old.is_lost,old.request_location_next_wake)
    is distinct from (new.owner_id,new.location_tracking_enabled,new.is_lost,new.request_location_next_wake)
  then new.location_request_version:=old.location_request_version+1;
  else new.location_request_version:=old.location_request_version;
  end if;
  return new;
end $generation$;
create trigger advance_location_request_version before update on public.devices
for each row execute function private.advance_location_request_version();

create or replace function public.device_checkin_authorize(p_device_id uuid,p_device_token text)
returns jsonb language plpgsql security definer set search_path='' as $authorize$
declare device public.devices%rowtype;
begin
  select * into device from public.devices where id=p_device_id;
  if not found or device.credential_hash is null
     or device.credential_hash<>encode(extensions.digest(coalesce(p_device_token,''),'sha256'),'hex')
  then raise exception 'device_auth_failed' using errcode='28000'; end if;
  return jsonb_build_object('device_id',device.id,'owner_id',device.owner_id,
    'location_tracking_enabled',device.location_tracking_enabled,'is_lost',device.is_lost,
    'request_location_next_wake',device.request_location_next_wake,
    'location_request_version',device.location_request_version);
end $authorize$;

alter function public.record_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean) rename to record_authorized_device_checkin;
alter function public.record_authorized_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean) set schema private;
revoke all on function private.record_authorized_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean)
  from public,anon,authenticated,service_role,amuslate_ai_worker;

create function public.record_device_checkin(
  p_device_id uuid,p_device_token text,p_observed_at timestamptz,p_battery_pct integer,p_wifi_aps jsonb,
  p_nearby_units jsonb default null,p_resolved_location jsonb default null,p_scan_completed boolean default false,
  p_location_request_version bigint default null
)
returns jsonb language plpgsql security definer set search_path='' as $record$
declare
  device public.devices%rowtype;
  allow_location boolean;
  result jsonb;
  request_version bigint;
begin
  -- Recheck against current consent under the device lock after any external
  -- resolver call. A stale scan is discarded even after a later re-opt-in.
  select * into device from public.devices where id=p_device_id for update;
  if not found or device.credential_hash is null
     or device.credential_hash<>encode(extensions.digest(coalesce(p_device_token,''),'sha256'),'hex')
  then raise exception 'device_auth_failed' using errcode='28000'; end if;

  allow_location:=device.owner_id is not null and device.location_tracking_enabled
    and (device.request_location_next_wake or device.is_lost)
    and p_scan_completed is true and p_location_request_version is not distinct from device.location_request_version;
  result:=private.record_authorized_device_checkin(
    p_device_id,p_device_token,p_observed_at,p_battery_pct,
    case when allow_location then p_wifi_aps else '[]'::jsonb end,
    case when allow_location then p_nearby_units end,
    case when allow_location then p_resolved_location end,
    allow_location
  );
  select location_request_version into request_version from public.devices where id=p_device_id;
  return jsonb_set(result,'{directives,location_request_version}',to_jsonb(request_version),true);
end $record$;

create index device_alert_outbox_undelivered_device on public.device_alert_outbox(device_id)
  where status in ('pending','sending');

-- Pending work from a previous owner or a disabled device must stay closed
-- if the current owner later changes their consent.
delete from public.device_alert_outbox o using public.devices d
where o.device_id=d.id and o.status in ('pending','sending')
  and (not d.location_tracking_enabled or d.owner_id is distinct from o.owner_id);

alter table public.device_audit_events drop constraint device_audit_events_action_check,
  add constraint device_audit_events_action_check check (action in (
    'claimed','tracking_enabled','tracking_disabled','marked_lost','marked_found',
    'location_first_fix','location_changed','credential_rotated','location_requested','location_request_cancelled'
  ));

create function public.request_device_location_once(p_device_id uuid)
returns jsonb language plpgsql security definer set search_path='' as $once$
declare
  actor uuid:=auth.uid();
  device public.devices%rowtype;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  select * into device from public.devices where id=p_device_id for update;
  if not found or device.owner_id is null
     or (device.owner_id is distinct from actor and not (select private.is_admin()))
  then raise exception 'device_not_owned' using errcode='42501'; end if;
  if not device.location_tracking_enabled then
    raise exception 'location_tracking_opt_out' using errcode='23514';
  end if;
  if not device.request_location_next_wake then
    update public.devices set request_location_next_wake=true where id=p_device_id returning * into device;
    insert into public.device_audit_events(device_id,owner_id,actor_id,action)
      values(p_device_id,device.owner_id,actor,'location_requested');
  end if;
  return jsonb_build_object('device_id',device.id,'is_lost',device.is_lost,'request_location_next_wake',true,
    'location_request_version',device.location_request_version);
end $once$;

create function private.stop_pending_device_location_work(p_device_id uuid)
returns void language plpgsql security invoker set search_path='' as $stop$
begin
  update public.devices set candidate_location_lat=null,candidate_location_lon=null,
    candidate_location_count=0,candidate_location_last_seen_at=null where id=p_device_id;
  delete from public.device_alert_outbox where device_id=p_device_id and status in ('pending','sending');
end $stop$;

alter function public.set_device_location_tracking(uuid,boolean) set schema private;
revoke all on function private.set_device_location_tracking(uuid,boolean)
  from public,anon,authenticated,service_role,amuslate_ai_worker;

create function public.set_device_location_tracking(p_device_id uuid,p_enabled boolean)
returns void language plpgsql security definer set search_path='' as $tracking$
declare actor uuid:=auth.uid(); owner uuid;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_enabled is true then
    select owner_id into owner from public.devices where id=p_device_id for update;
    if not found or owner is distinct from actor then
      raise exception 'location_consent_requires_owner' using errcode='42501';
    end if;
  end if;
  perform private.set_device_location_tracking(p_device_id,p_enabled);
  if p_enabled is false then perform private.stop_pending_device_location_work(p_device_id); end if;
end $tracking$;

alter function public.set_device_lost(uuid,boolean) set schema private;
revoke all on function private.set_device_lost(uuid,boolean)
  from public,anon,authenticated,service_role,amuslate_ai_worker;

create function public.set_device_lost(p_device_id uuid,p_is_lost boolean)
returns jsonb language plpgsql security definer set search_path='' as $lost$
declare
  actor uuid:=auth.uid();
  device public.devices%rowtype;
  result jsonb;
begin
  if p_is_lost is false and actor is not null then
    select * into device from public.devices where id=p_device_id for update;
  end if;
  result:=private.set_device_lost(p_device_id,p_is_lost);
  if p_is_lost is false then
    perform private.stop_pending_device_location_work(p_device_id);
    if not device.is_lost and device.request_location_next_wake then
      insert into public.device_audit_events(device_id,owner_id,actor_id,action)
        values(p_device_id,device.owner_id,actor,'location_request_cancelled');
    end if;
  end if;
  return result;
end $lost$;

create or replace function public.claim_pending_location_alerts(p_limit integer default 20)
returns table (
  outbox_id uuid,event_id uuid,device_id uuid,owner_id uuid,event_type text,
  latitude double precision,longitude double precision,accuracy_m double precision,
  confidence double precision,provider text,observed_at timestamptz
)
language plpgsql security definer set search_path='' as $claim$
begin
  update public.device_alert_outbox
    set status=case when attempts>=5 then 'failed' else 'pending' end,claimed_at=null
    where status='sending' and claimed_at<now()-interval '10 minutes';
  return query
  with picked as (
    select o.id from public.device_alert_outbox o
    join public.devices d on d.id=o.device_id and d.owner_id=o.owner_id
    where o.status='pending' and o.next_attempt_at<=now() and o.attempts<5 and d.location_tracking_enabled
    order by o.created_at,o.id
    limit greatest(1,least(coalesce(p_limit,20),100))
    for update of o skip locked
  ), claimed as (
    update public.device_alert_outbox o
    set status='sending',attempts=attempts+1,claimed_at=now()
    from picked where o.id=picked.id returning o.*
  )
  select c.id,e.id,e.device_id,e.owner_id,e.event_type,e.latitude,e.longitude,
    e.accuracy_m,e.confidence,e.provider,e.observed_at
  from claimed c join public.device_location_events e on e.id=c.event_id
    and e.device_id=c.device_id and e.owner_id=c.owner_id;
end $claim$;

create function public.location_alert_still_authorized(p_outbox_id uuid)
returns boolean language sql stable security definer set search_path='' as $eligible$
  select exists (
    select 1 from public.device_alert_outbox o
    join public.devices d on d.id=o.device_id and d.owner_id=o.owner_id
    where o.id=p_outbox_id and o.status='sending' and d.location_tracking_enabled
  )
$eligible$;

revoke all on function private.advance_location_request_version(),private.stop_pending_device_location_work(uuid),
  public.set_device_location_tracking(uuid,boolean),public.set_device_lost(uuid,boolean),
  public.request_device_location_once(uuid),public.device_checkin_authorize(uuid,text),public.claim_pending_location_alerts(integer),
  public.record_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean,bigint),
  public.location_alert_still_authorized(uuid)
  from public,anon,authenticated,service_role,amuslate_ai_worker;
grant execute on function public.set_device_location_tracking(uuid,boolean),public.set_device_lost(uuid,boolean),
  public.request_device_location_once(uuid) to authenticated;
grant execute on function public.device_checkin_authorize(uuid,text),public.claim_pending_location_alerts(integer),
  public.record_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean,bigint),
  public.location_alert_still_authorized(uuid) to service_role;

-- Preserve directive UUID validation and check-in receipts.
CREATE OR REPLACE FUNCTION public.record_device_checkin_v2(p_device_id uuid, p_device_token text, p_submission_id uuid, p_observed_at timestamp with time zone, p_battery_pct integer, p_wifi_aps jsonb, p_resolved_location jsonb DEFAULT NULL::jsonb, p_scan_completed boolean DEFAULT false, p_location_directive_id uuid DEFAULT NULL::uuid)
 RETURNS jsonb
 LANGUAGE plpgsql
 SECURITY DEFINER
 SET search_path TO ''
AS $function$
declare
  device_row public.devices%rowtype;
  previous private.device_checkin_receipts%rowtype;
  input_digest bytea;
  result jsonb;
  current_directives jsonb;
  current_scan boolean;
begin
  -- Serialize receipt lookup and creation with ingest, transfer and opt-out.
  select * into device_row from public.devices where id = p_device_id for update;
  if not found or device_row.credential_hash is null
     or device_row.credential_hash <> encode(extensions.digest(coalesce(p_device_token, ''), 'sha256'), 'hex') then
    raise exception 'device_auth_failed' using errcode = '28000';
  end if;
  if p_submission_id is null or p_observed_at is null
     or p_observed_at < now() - interval '14 days'
     or p_observed_at > now() + interval '10 minutes'
     or pg_column_size(coalesce(p_wifi_aps, '[]'::jsonb)) > 4096 then
    raise exception 'invalid_checkin_request' using errcode = '22023';
  end if;

  -- Provider resolution is server-derived and may differ on an HTTP retry.
  -- Store a digest rather than another copy of Wi-Fi observations.
  input_digest := extensions.digest(jsonb_build_array(
    device_row.credential_hash, extract(epoch from p_observed_at), p_battery_pct, coalesce(p_wifi_aps, '[]'::jsonb),
    coalesce(p_scan_completed, false), p_location_directive_id
  )::text, 'sha256');
  select * into previous from private.device_checkin_receipts
   where device_id = p_device_id and submission_id = p_submission_id;
  if found then
    if previous.request_digest is distinct from input_digest then
      raise exception 'checkin_submission_payload_mismatch' using errcode = '22023';
    end if;
    result := previous.receipt;
  else
    current_scan := p_location_directive_id is not null
      and p_location_directive_id = device_row.location_directive_id;
    result := public.record_device_checkin(p_device_id, p_device_token, p_observed_at,
      p_battery_pct, case when current_scan then p_wifi_aps else '[]'::jsonb end,
      null, case when current_scan then p_resolved_location else null end,
      current_scan and coalesce(p_scan_completed, false), device_row.location_request_version);
    result := (result - 'directives') || jsonb_build_object('submission_id', p_submission_id);
    insert into private.device_checkin_receipts(device_id, submission_id, request_digest, receipt, expires_at)
      values (p_device_id, p_submission_id, input_digest, result, p_observed_at + interval '14 days');
    delete from private.device_checkin_receipts
      where device_id = p_device_id and expires_at < now();
  end if;

  -- A receipt is immutable. Directives are returned separately and reflect
  -- the current authorization even when a prior receipt is replayed.
  select jsonb_build_object('location_directive_id', location_directive_id, 'is_lost', is_lost, 'silent', true,
    'location_tracking_enabled', location_tracking_enabled,
    'request_location_next_wake', request_location_next_wake)
    into current_directives from public.devices where id = p_device_id;
  return jsonb_build_object('receipt', result, 'directives', current_directives);
end;
$function$
;


-- scoped_admin_policy


create table private.admin_permissions (
  account_id uuid not null references public.profiles(id) on delete cascade,
  permission text not null check (permission in ('groups.manage','restrictions.manage','audit.read','devices.provision')),
  primary key (account_id,permission)
);
alter table private.admin_permissions enable row level security;
revoke all on private.admin_permissions from public,anon,authenticated,service_role,amuslate_ai_worker;

create table private.admin_audit_events (
  id bigint generated always as identity primary key,
  occurred_at timestamptz not null default clock_timestamp(),
  actor_id uuid references private.account_identities(id),
  resource text not null check (resource in ('groups','group_members','game_restrictions','admin_permissions')),
  operation text not null check (operation in ('insert','update','delete')),
  changed_fields text[] not null,
  before_state jsonb,
  after_state jsonb
);
alter table private.admin_audit_events enable row level security;
revoke all on private.admin_audit_events from public,anon,authenticated,service_role,amuslate_ai_worker;
revoke all on sequence private.admin_audit_events_id_seq
  from public,anon,authenticated,service_role,amuslate_ai_worker;

create function private.admin_audit_projection(p_resource text,p_row jsonb)
returns jsonb language sql immutable strict set search_path='' as $projection$
  select case p_resource
    when 'groups' then jsonb_build_object('group_id',p_row->'id','created_by',p_row->'created_by')
    when 'group_members' then jsonb_build_object('group_id',p_row->'group_id',
      'account_id',p_row->'user_id','added_by',p_row->'added_by')
    when 'game_restrictions' then jsonb_build_object('restriction_id',p_row->'id',
      'game_id',p_row->'game_id','account_id',p_row->'target_user_id','group_id',p_row->'target_group_id',
      'created_by',p_row->'created_by')
    when 'admin_permissions' then p_row
  end
$projection$;

create function private.record_admin_policy_change()
returns trigger language plpgsql security definer set search_path='' as $audit$
declare
  actor uuid:=auth.uid();
  previous jsonb;
  next_row jsonb;
  fields text[];
begin
  if tg_op<>'INSERT' then previous:=to_jsonb(old); end if;
  if tg_op<>'DELETE' then next_row:=to_jsonb(new); end if;
  if previous is not distinct from next_row then return null; end if;

  if actor is not null and not exists (
    select 1 from private.account_identities a where a.id=actor and a.retired_at is null
  ) then actor:=null; end if;

  select coalesce(array_agg(key order by key),array[]::text[]) into fields
  from jsonb_object_keys(coalesce(next_row,previous)) as keys(key)
  where previous->key is distinct from next_row->key;

  insert into private.admin_audit_events(actor_id,resource,operation,changed_fields,before_state,after_state)
  values (actor,tg_table_name,lower(tg_op),fields,
    private.admin_audit_projection(tg_table_name,previous),
    private.admin_audit_projection(tg_table_name,next_row));
  return null;
end $audit$;

create trigger audit_groups after insert or update or delete on public.groups
for each row execute function private.record_admin_policy_change();
create trigger audit_group_members after insert or update or delete on public.group_members
for each row execute function private.record_admin_policy_change();
create trigger audit_game_restrictions after insert or update or delete on public.game_restrictions
for each row execute function private.record_admin_policy_change();
create trigger audit_admin_permissions after insert or update or delete on private.admin_permissions
for each row execute function private.record_admin_policy_change();

create function private.has_admin_permission(p_permission text)
returns boolean language sql stable security definer set search_path='' as $allowed$
  select exists (
    select 1 from private.admin_permissions g
    join public.profiles p on p.id=g.account_id and p.role='admin'
    where g.account_id=(select auth.uid()) and g.permission=p_permission
      and exists(select from private.preview_site_owner where account_id=g.account_id)
  )
$allowed$;

create function private.require_admin_permission(p_permission text)
returns uuid language plpgsql security invoker set search_path='' as $require$
declare actor uuid:=auth.uid();
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  perform private.beta_owner();
  -- Hold the role and scoped grant through the operation so a concurrent
  -- demotion or revocation takes effect at one well-defined boundary.
  perform 1 from public.profiles where id=actor and role='admin' for share;
  if not found then raise exception 'admin_permission_required' using errcode='42501'; end if;
  perform 1 from private.admin_permissions where account_id=actor and permission=p_permission for share;
  if not found then raise exception 'admin_permission_required' using errcode='42501'; end if;
  return actor;
end $require$;

-- Permission management stays with the database operator. The application
-- cannot mint administrator roles or delegate its own scopes.
create function private.set_admin_permission(p_account_id uuid,p_permission text,p_enabled boolean)
returns boolean language plpgsql security invoker set search_path='' as $grant$
begin
  if p_account_id is null or p_permission is null or p_enabled is null
     or p_permission not in ('groups.manage','restrictions.manage','audit.read','devices.provision')
  then raise exception 'invalid_admin_permission' using errcode='22023'; end if;
  if p_enabled then
    perform 1 from public.profiles where id=p_account_id and role='admin' for share;
    if not found then raise exception 'admin_account_required' using errcode='42501'; end if;
    insert into private.admin_permissions(account_id,permission) values(p_account_id,p_permission)
      on conflict do nothing;
  else
    delete from private.admin_permissions where account_id=p_account_id and permission=p_permission;
  end if;
  return found;
end $grant$;

create function private.clear_demoted_admin_permissions()
returns trigger language plpgsql security invoker set search_path='' as $demote$
begin
  delete from private.admin_permissions where account_id=new.id;
  return null;
end $demote$;
create trigger clear_demoted_admin_permissions after update of role on public.profiles
for each row when (old.role='admin' and new.role<>'admin')
execute function private.clear_demoted_admin_permissions();

-- Lock policy tables in the existing match-admission and account-erasure order.
create function private.lock_policy_changes()
returns void language plpgsql security invoker set search_path='' as $lock$
begin
  lock table public.game_restrictions,public.group_members in row exclusive mode;
end $lock$;

revoke insert,update,delete,truncate on public.groups,public.group_members,public.game_restrictions
  from public,anon,authenticated,service_role,amuslate_ai_worker;
drop policy groups_admin_write_policy on public.groups;
drop policy group_members_admin_write_policy on public.group_members;
drop policy game_restrictions_admin_write_policy on public.game_restrictions;

alter policy groups_select_policy on public.groups using (
  (select private.has_admin_permission('groups.manage'))
  or (select private.has_admin_permission('restrictions.manage'))
  or exists (select 1 from public.group_members gm where gm.group_id=groups.id and gm.user_id=(select auth.uid()))
);
alter policy group_members_select_policy on public.group_members using (
  (select private.has_admin_permission('groups.manage')) or user_id=(select auth.uid())
);
alter policy game_restrictions_select_policy on public.game_restrictions using (
  (select private.has_admin_permission('restrictions.manage'))
  or target_user_id=(select auth.uid())
  or exists (
    select 1 from public.group_members gm
    where gm.group_id=game_restrictions.target_group_id and gm.user_id=(select auth.uid())
  )
);

create function public.admin_create_group(p_name text,p_description text default null)
returns uuid language plpgsql security definer set search_path='' as $create$
declare actor uuid:=private.require_admin_permission('groups.manage'); group_id uuid;
begin
  if p_name is null or char_length(btrim(p_name)) not between 1 and 80
     or btrim(p_name)~'[[:cntrl:]]' or char_length(p_description)>300
  then raise exception 'invalid_group_details' using errcode='22023'; end if;
  insert into public.groups(name,description,created_by)
    values(btrim(p_name),nullif(btrim(p_description),''),actor) returning id into group_id;
  return group_id;
end $create$;

create function public.admin_update_group(p_group_id uuid,p_name text,p_description text default null)
returns boolean language plpgsql security definer set search_path='' as $update$
begin
  perform private.require_admin_permission('groups.manage');
  if p_group_id is null or p_name is null or char_length(btrim(p_name)) not between 1 and 80
     or btrim(p_name)~'[[:cntrl:]]' or char_length(p_description)>300
  then raise exception 'invalid_group_details' using errcode='22023'; end if;
  update public.groups set name=btrim(p_name),description=nullif(btrim(p_description),'')
    where id=p_group_id and (name,description) is distinct from (btrim(p_name),nullif(btrim(p_description),''));
  return found;
end $update$;

create function public.admin_delete_group(p_group_id uuid)
returns boolean language plpgsql security definer set search_path='' as $remove$
begin
  perform private.require_admin_permission('groups.manage');
  if p_group_id is null then raise exception 'invalid_group_id' using errcode='22023'; end if;
  perform private.lock_policy_changes();
  perform 1 from public.groups where id=p_group_id for update;
  if not found then return false; end if;
  if exists (select 1 from public.game_restrictions where target_group_id=p_group_id) then
    raise exception 'group_has_game_restrictions' using errcode='55000';
  end if;
  delete from public.groups where id=p_group_id;
  return found;
end $remove$;

create function public.admin_set_group_member(p_group_id uuid,p_account_id uuid,p_is_member boolean)
returns boolean language plpgsql security definer set search_path='' as $member$
declare actor uuid:=private.require_admin_permission('groups.manage');
begin
  if p_group_id is null or p_account_id is null or p_is_member is null then
    raise exception 'invalid_group_membership' using errcode='22023';
  end if;
  perform private.lock_policy_changes();
  if p_is_member then
    insert into public.group_members(group_id,user_id,added_by) values(p_group_id,p_account_id,actor)
      on conflict (group_id,user_id) do nothing;
  else
    delete from public.group_members where group_id=p_group_id and user_id=p_account_id;
  end if;
  return found;
end $member$;

create function public.admin_create_game_restriction(
  p_game_id text,p_account_id uuid,p_group_id uuid,p_reason text default null
)
returns uuid language plpgsql security definer set search_path='' as $create$
declare actor uuid:=private.require_admin_permission('restrictions.manage'); restriction_id uuid;
begin
  if p_game_id is null or num_nonnulls(p_account_id,p_group_id)<>1 or char_length(p_reason)>300 then
    raise exception 'invalid_game_restriction' using errcode='22023';
  end if;
  perform private.lock_policy_changes();
  insert into public.game_restrictions(game_id,target_user_id,target_group_id,reason,created_by)
    values(p_game_id,p_account_id,p_group_id,nullif(btrim(p_reason),''),actor) returning id into restriction_id;
  return restriction_id;
end $create$;

create function public.admin_update_game_restriction(p_restriction_id uuid,p_reason text)
returns boolean language plpgsql security definer set search_path='' as $update$
begin
  perform private.require_admin_permission('restrictions.manage');
  if p_restriction_id is null or char_length(p_reason)>300 then
    raise exception 'invalid_game_restriction' using errcode='22023';
  end if;
  perform private.lock_policy_changes();
  update public.game_restrictions set reason=nullif(btrim(p_reason),'')
    where id=p_restriction_id and reason is distinct from nullif(btrim(p_reason),'');
  return found;
end $update$;

create function public.admin_delete_game_restriction(p_restriction_id uuid)
returns boolean language plpgsql security definer set search_path='' as $remove$
begin
  perform private.require_admin_permission('restrictions.manage');
  if p_restriction_id is null then raise exception 'invalid_game_restriction' using errcode='22023'; end if;
  perform private.lock_policy_changes();
  delete from public.game_restrictions where id=p_restriction_id;
  return found;
end $remove$;

create function public.admin_audit_page(p_before_id bigint default null,p_limit integer default 20)
returns jsonb language plpgsql security definer set search_path='' as $page$
declare result jsonb;
begin
  perform private.require_admin_permission('audit.read');
  if p_limit is null or p_limit not between 1 and 100 or p_before_id<1 then
    raise exception 'invalid_audit_page' using errcode='22023';
  end if;
  select coalesce(jsonb_agg(to_jsonb(page)||jsonb_build_object('id',page.id::text) order by page.id desc),'[]')
    into result
  from (
    select * from private.admin_audit_events where p_before_id is null or id<p_before_id
    order by id desc limit p_limit
  ) page;
  return result;
end $page$;

revoke all on function private.admin_audit_projection(text,jsonb),private.record_admin_policy_change(),
  private.has_admin_permission(text),private.require_admin_permission(text),
  private.set_admin_permission(uuid,text,boolean),private.clear_demoted_admin_permissions(),private.lock_policy_changes(),
  public.admin_create_group(text,text),public.admin_update_group(uuid,text,text),public.admin_delete_group(uuid),
  public.admin_set_group_member(uuid,uuid,boolean),public.admin_create_game_restriction(text,uuid,uuid,text),
  public.admin_update_game_restriction(uuid,text),public.admin_delete_game_restriction(uuid),
  public.admin_audit_page(bigint,integer)
  from public,anon,authenticated,service_role,amuslate_ai_worker;
grant execute on function private.has_admin_permission(text),
  public.admin_create_group(text,text),public.admin_update_group(uuid,text,text),public.admin_delete_group(uuid),
  public.admin_set_group_member(uuid,uuid,boolean),public.admin_create_game_restriction(text,uuid,uuid,text),
  public.admin_update_game_restriction(uuid,text),public.admin_delete_game_restriction(uuid),
  public.admin_audit_page(bigint,integer) to authenticated;


-- device_pairing


create table private.device_pairing_enrollments (
  device_id uuid primary key references public.devices(id) on delete cascade,
  setup_key_hash text not null check (setup_key_hash~'^[0-9a-f]{64}$'),
  expires_at timestamptz not null
);
create table private.device_pairing_attempts (
  device_id uuid primary key references public.devices(id) on delete cascade,
  attempt_id uuid not null unique,
  display_code_hash text not null check (display_code_hash~'^[0-9a-f]{64}$'),
  poll_secret_hash text not null check (poll_secret_hash~'^[0-9a-f]{64}$'),
  checkin_token_hash text not null check (checkin_token_hash~'^[0-9a-f]{64}$'),
  expires_at timestamptz not null,
  paired_at timestamptz,
  check (poll_secret_hash<>checkin_token_hash and display_code_hash<>poll_secret_hash
    and display_code_hash<>checkin_token_hash)
);
alter table private.device_pairing_enrollments enable row level security;
alter table private.device_pairing_attempts enable row level security;
revoke all on private.device_pairing_enrollments,private.device_pairing_attempts
  from public,anon,authenticated,service_role,amuslate_ai_worker;

alter table public.device_audit_events drop constraint device_audit_events_action_check,
  add constraint device_audit_events_action_check check (action in (
    'claimed','tracking_enabled','tracking_disabled','marked_lost','marked_found',
    'location_first_fix','location_changed','credential_rotated','location_requested','location_request_cancelled',
    'pairing_provisioned','pairing_started','unpaired'
  ));

-- Active credentials are untouched. Inventory still carrying an unused legacy
-- claim code requires scoped reprovisioning when this candidate is promoted.
revoke all on function public.claim_device(text,text,text)
  from public,anon,authenticated,service_role,amuslate_ai_worker;
do $guard_beta$ begin
 if exists(select from public.devices where claim_code_hash is not null) then raise exception 'legacy claim requires review'; end if;
end $guard_beta$;

create function public.admin_provision_device(p_hardware_uid text,p_friendly_name text)
returns jsonb language plpgsql security definer set search_path='' as $provision$
declare
  actor uuid:=private.require_admin_permission('devices.provision');
  device public.devices%rowtype;
  setup_key text;
  expiry timestamptz;
begin
  if p_hardware_uid is null or p_hardware_uid collate pg_catalog."C" !~ '^[A-Za-z0-9][A-Za-z0-9_.:-]{3,127}$'
     or p_friendly_name is null or char_length(btrim(p_friendly_name)) not between 1 and 64
     or p_friendly_name~'[[:cntrl:]]'
  then raise exception 'invalid_device_provisioning' using errcode='22023'; end if;

  insert into public.devices(hardware_uid,friendly_name) values (p_hardware_uid,btrim(p_friendly_name))
    on conflict (hardware_uid) do nothing;
  select * into device from public.devices where hardware_uid=p_hardware_uid for update;
  if device.owner_id is not null then raise exception 'device_already_paired' using errcode='55000'; end if;

  setup_key:=encode(extensions.gen_random_bytes(32),'hex');
  expiry:=clock_timestamp()+interval '24 hours';
  -- An older inventory row may have been unassigned before consent cleanup
  -- existed. Scrub its old operational data before issuing a fresh setup key.
  update public.devices set owner_id=null,friendly_name=btrim(p_friendly_name),
    location_tracking_enabled=false,is_lost=false,request_location_next_wake=false
    where id=device.id;
  delete from public.device_checkins where device_id=device.id;
  delete from public.device_alert_outbox where device_id=device.id and status in ('pending','sending');
  delete from private.device_pairing_attempts where device_id=device.id;
  insert into private.device_pairing_enrollments(device_id,setup_key_hash,expires_at)
    values (device.id,encode(extensions.digest(setup_key,'sha256'),'hex'),expiry)
    on conflict (device_id) do update set setup_key_hash=excluded.setup_key_hash,expires_at=excluded.expires_at;
  insert into public.device_audit_events(device_id,actor_id,action)
    values (device.id,actor,'pairing_provisioned');
  return jsonb_build_object('device_id',device.id,'setup_key',setup_key,'expires_at',expiry);
end $provision$;

create function private.device_pairing_receipt(p_attempt private.device_pairing_attempts,p_state text)
returns jsonb language sql stable set search_path='' as $receipt$
  select jsonb_build_object('device_id',p_attempt.device_id,'attempt_id',p_attempt.attempt_id,
    'state',p_state,'expires_at',p_attempt.expires_at,'paired_at',p_attempt.paired_at)
$receipt$;

-- Called exclusively by the trusted device Edge Function. The console generates
-- its check-in token, physical display code and poll secret before transmission.
create function public.begin_device_pairing(
  p_hardware_uid text,p_setup_key text,p_attempt_id uuid,p_display_code_hash text,
  p_poll_secret_hash text,p_checkin_token_hash text
)
returns jsonb language plpgsql security definer set search_path='' as $begin$
declare
  device public.devices%rowtype;
  enrollment private.device_pairing_enrollments%rowtype;
  attempt private.device_pairing_attempts%rowtype;
  setup_hash text;
  checked_at timestamptz;
begin
  if p_hardware_uid is null or p_hardware_uid collate pg_catalog."C" !~ '^[A-Za-z0-9][A-Za-z0-9_.:-]{3,127}$'
     or p_attempt_id is null or p_setup_key is null or p_setup_key!~'^[0-9a-f]{64}$'
     or p_display_code_hash is null or p_display_code_hash!~'^[0-9a-f]{64}$'
     or p_poll_secret_hash is null or p_poll_secret_hash!~'^[0-9a-f]{64}$'
     or p_checkin_token_hash is null or p_checkin_token_hash!~'^[0-9a-f]{64}$'
     or p_display_code_hash in (p_poll_secret_hash,p_checkin_token_hash)
     or p_poll_secret_hash=p_checkin_token_hash
  then raise exception 'invalid_pairing_request' using errcode='22023'; end if;

  setup_hash:=encode(extensions.digest(p_setup_key,'sha256'),'hex');
  -- Reject invalid keys before taking a device-level write lock, then recheck
  -- the active enrollment after acquiring it.
  select d.* into device from public.devices d
  join private.device_pairing_enrollments e on e.device_id=d.id
  where d.hardware_uid=p_hardware_uid and d.owner_id is null
    and e.setup_key_hash=setup_hash and e.expires_at>clock_timestamp()
  for update of d;
  if not found then raise exception 'device_pairing_denied' using errcode='42501'; end if;

  checked_at:=clock_timestamp();
  select * into enrollment from private.device_pairing_enrollments where device_id=device.id;
  if not found or enrollment.setup_key_hash is distinct from setup_hash or enrollment.expires_at<=checked_at then
    raise exception 'device_pairing_denied' using errcode='42501';
  end if;
  select * into attempt from private.device_pairing_attempts where device_id=device.id;
  if found then
    if attempt.attempt_id=p_attempt_id then
      if (attempt.display_code_hash,attempt.poll_secret_hash,attempt.checkin_token_hash)
        is distinct from (p_display_code_hash,p_poll_secret_hash,p_checkin_token_hash)
      then raise exception 'pairing_attempt_payload_conflict' using errcode='22023'; end if;
      return private.device_pairing_receipt(attempt,case when attempt.expires_at>checked_at then 'pending' else 'expired' end);
    end if;
    if attempt.expires_at>checked_at then raise exception 'device_pairing_busy' using errcode='55000'; end if;
    delete from private.device_pairing_attempts where device_id=device.id;
  end if;

  insert into private.device_pairing_attempts(device_id,attempt_id,display_code_hash,poll_secret_hash,
    checkin_token_hash,expires_at) values (device.id,p_attempt_id,p_display_code_hash,p_poll_secret_hash,
    p_checkin_token_hash,least(enrollment.expires_at,checked_at+interval '10 minutes'))
    returning * into attempt;
  insert into public.device_audit_events(device_id,action,metadata)
    values (device.id,'pairing_started',jsonb_build_object('attempt_id',p_attempt_id));
  return private.device_pairing_receipt(attempt,'pending');
end $begin$;

create function public.poll_device_pairing(p_attempt_id uuid,p_poll_secret text)
returns jsonb language plpgsql stable security definer set search_path='' as $poll$
declare
  attempt private.device_pairing_attempts%rowtype;
  device public.devices%rowtype;
begin
  if p_attempt_id is null or p_poll_secret is null or p_poll_secret!~'^[0-9a-f]{64}$' then
    raise exception 'invalid_pairing_request' using errcode='22023';
  end if;
  select * into attempt from private.device_pairing_attempts
    where attempt_id=p_attempt_id and poll_secret_hash=encode(extensions.digest(p_poll_secret,'sha256'),'hex');
  if not found then raise exception 'device_pairing_denied' using errcode='42501'; end if;
  select * into device from public.devices where id=attempt.device_id;

  if attempt.paired_at is not null then
    if device.owner_id is null or device.credential_hash is distinct from attempt.checkin_token_hash then
      raise exception 'device_pairing_denied' using errcode='42501';
    end if;
    return private.device_pairing_receipt(attempt,'paired');
  end if;
  return private.device_pairing_receipt(attempt,case when attempt.expires_at>clock_timestamp() then 'pending' else 'expired' end);
end $poll$;

create function public.confirm_device_pairing(p_hardware_uid text,p_display_code text,p_friendly_name text default null)
returns jsonb language plpgsql security definer set search_path='' as $confirm$
declare
  actor uuid:=auth.uid();
  device public.devices%rowtype;
  attempt private.device_pairing_attempts%rowtype;
  canonical_code text;
  code_hash text;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_hardware_uid is null or p_hardware_uid collate pg_catalog."C" !~ '^[A-Za-z0-9][A-Za-z0-9_.:-]{3,127}$'
     or p_display_code is null or char_length(p_display_code) not between 16 and 24
     or char_length(btrim(p_friendly_name))>64 or p_friendly_name~'[[:cntrl:]]'
  then raise exception 'invalid_pairing_confirmation' using errcode='22023'; end if;
  canonical_code:=lower(translate(p_display_code,'- ','') collate pg_catalog."C");
  if canonical_code!~'^[0-9a-f]{16}$' then raise exception 'invalid_pairing_confirmation' using errcode='22023'; end if;
  code_hash:=encode(extensions.digest(canonical_code,'sha256'),'hex');

  select d.* into device from public.devices d
  join private.device_pairing_attempts a on a.device_id=d.id and a.display_code_hash=code_hash
  where d.hardware_uid=p_hardware_uid and (d.owner_id is null or d.owner_id=actor)
  for update of d;
  if not found then raise exception 'device_pairing_denied' using errcode='42501'; end if;
  select * into attempt from private.device_pairing_attempts where device_id=device.id;
  if not found or attempt.display_code_hash is distinct from code_hash then
    raise exception 'device_pairing_denied' using errcode='42501';
  end if;
  if device.owner_id=actor and attempt.paired_at is not null and device.credential_hash=attempt.checkin_token_hash then
    return private.device_pairing_receipt(attempt,'paired');
  end if;
  if device.owner_id is not null or attempt.paired_at is not null or attempt.expires_at<=clock_timestamp() then
    raise exception 'device_pairing_denied' using errcode='42501';
  end if;

  update public.devices set owner_id=actor,friendly_name=coalesce(nullif(btrim(p_friendly_name),''),device.friendly_name),
    location_tracking_enabled=false,is_lost=false,request_location_next_wake=false,
    credential_hash=attempt.checkin_token_hash,credential_issued_at=now(),claim_code_hash=null
    where id=device.id;
  update private.device_pairing_attempts set paired_at=clock_timestamp()
    where device_id=device.id returning * into attempt;
  delete from private.device_pairing_enrollments where device_id=device.id;
  insert into public.device_audit_events(device_id,owner_id,actor_id,action,metadata)
    values(device.id,actor,actor,'claimed',jsonb_build_object('attempt_id',attempt.attempt_id));
  return private.device_pairing_receipt(attempt,'paired');
end $confirm$;

create function private.clear_unpaired_device_state()
returns trigger language plpgsql set search_path='' as $unpair$
begin
  if new.owner_id is not null then raise exception 'device_requires_unpair_before_transfer' using errcode='55000'; end if;
  if old.owner_id is not null then new.friendly_name:='Unpaired Amuslate'; end if;
  new.credential_hash:=null;
  new.credential_issued_at:=null;
  new.claim_code_hash:=null;
  new.location_tracking_enabled:=false;
  new.is_lost:=false;
  new.request_location_next_wake:=false;
  new.last_resolved_zone:=null;
  new.last_seen_at:=null;
  new.last_location_lat:=null;
  new.last_location_lon:=null;
  new.last_location_accuracy_m:=null;
  new.last_location_confidence:=null;
  new.last_location_provider:=null;
  new.last_location_observed_at:=null;
  new.candidate_location_lat:=null;
  new.candidate_location_lon:=null;
  new.candidate_location_count:=0;
  new.candidate_location_last_seen_at:=null;
  return new;
end $unpair$;
create trigger clear_unpaired_device_state before update of owner_id on public.devices
for each row when (new.owner_id is null or (old.owner_id is not null and new.owner_id is distinct from old.owner_id))
execute function private.clear_unpaired_device_state();

create function private.retire_unpaired_device_credentials()
returns trigger language plpgsql security definer set search_path='' as $retire$
begin
  delete from private.device_pairing_attempts where device_id=old.id;
  delete from private.device_pairing_enrollments where device_id=old.id;
  delete from public.device_checkins where device_id=old.id;
  delete from public.device_alert_outbox where device_id=old.id and status in ('pending','sending');
  insert into public.device_audit_events(device_id,owner_id,actor_id,action)
    values(old.id,old.owner_id,case when auth.uid()=old.owner_id then old.owner_id end,'unpaired');
  return null;
end $retire$;
create trigger retire_unpaired_device_credentials after update of owner_id on public.devices
for each row when (old.owner_id is not null and new.owner_id is distinct from old.owner_id)
execute function private.retire_unpaired_device_credentials();

create function public.revoke_device_pairing(p_device_id uuid)
returns boolean language plpgsql security definer set search_path='' as $revoke$
declare actor uuid:=auth.uid();
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_device_id is null then raise exception 'invalid_device_id' using errcode='22023'; end if;
  update public.devices set owner_id=null where id=p_device_id and owner_id=actor;
  if not found then raise exception 'device_pairing_denied' using errcode='42501'; end if;
  return true;
end $revoke$;

create function public.list_my_paired_devices(p_limit integer default 20,p_before_device_id uuid default null)
returns jsonb language plpgsql stable security definer set search_path='' as $list$
declare actor uuid:=auth.uid(); result jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_limit is null or p_limit not between 1 and 50 then raise exception 'invalid_device_page' using errcode='22023'; end if;
  select coalesce(jsonb_agg(page order by page.device_id desc),'[]'::jsonb) into result
  from (
    select d.id as device_id,d.hardware_uid,d.friendly_name,d.last_seen_at,d.location_tracking_enabled,d.is_lost
    from public.devices d where d.owner_id=actor and (p_before_device_id is null or d.id<p_before_device_id)
    order by d.id desc limit p_limit
  ) page;
  return result;
end $list$;

revoke all on function public.admin_provision_device(text,text),
  public.begin_device_pairing(text,text,uuid,text,text,text),public.poll_device_pairing(uuid,text),
  public.confirm_device_pairing(text,text,text),public.revoke_device_pairing(uuid),public.list_my_paired_devices(integer,uuid),
  private.device_pairing_receipt(private.device_pairing_attempts,text),
  private.clear_unpaired_device_state(),private.retire_unpaired_device_credentials()
  from public,anon,authenticated,service_role,amuslate_ai_worker;
grant execute on function public.admin_provision_device(text,text),
  public.confirm_device_pairing(text,text,text),public.revoke_device_pairing(uuid),
  public.list_my_paired_devices(integer,uuid) to authenticated;
grant execute on function public.begin_device_pairing(text,text,uuid,text,text,text),
  public.poll_device_pairing(uuid,text) to service_role;


-- device_recovery_permissions


alter table private.admin_permissions drop constraint admin_permissions_permission_check,
  add constraint admin_permissions_permission_check check (
    permission in ('groups.manage','restrictions.manage','audit.read','devices.provision','devices.recover')
  );

create or replace function private.set_admin_permission(p_account_id uuid,p_permission text,p_enabled boolean)
returns boolean language plpgsql security invoker set search_path='' as $grant$
begin
  if p_account_id is null or p_permission is null or p_enabled is null
     or p_permission not in ('groups.manage','restrictions.manage','audit.read','devices.provision','devices.recover')
  then raise exception 'invalid_admin_permission' using errcode='22023'; end if;
  if p_enabled then
    perform 1 from public.profiles where id=p_account_id and role='admin' for share;
    if not found then raise exception 'admin_account_required' using errcode='42501'; end if;
    insert into private.admin_permissions(account_id,permission) values(p_account_id,p_permission)
      on conflict do nothing;
  else
    delete from private.admin_permissions where account_id=p_account_id and permission=p_permission;
  end if;
  return found;
end $grant$;

-- Provisioning grants expose only unowned inventory through a narrow RPC.
-- Raw scan records and normalized coordinates are never a benefit of a scope.
drop policy devices_admin_policy on public.devices;
alter policy devices_owner_select_policy on public.devices using (owner_id=(select auth.uid()));
drop policy device_checkins_admin_select_policy on public.device_checkins;
alter policy device_location_events_owner_select on public.device_location_events
  using (owner_id=(select auth.uid()));
alter policy device_audit_events_owner_select on public.device_audit_events
  using (owner_id=(select auth.uid()));

create function public.admin_list_unpaired_devices(p_limit integer default 20,p_before_device_id uuid default null)
returns jsonb language plpgsql security definer set search_path='' as $inventory$
declare result jsonb;
begin
  perform private.require_admin_permission('devices.provision');
  if p_limit is null or p_limit not between 1 and 50 then raise exception 'invalid_device_page' using errcode='22023'; end if;
  select coalesce(jsonb_agg(page order by page.device_id desc),'[]'::jsonb) into result
  from (
    select d.id as device_id,d.hardware_uid,d.friendly_name
    from public.devices d where d.owner_id is null and (p_before_device_id is null or d.id<p_before_device_id)
    order by d.id desc limit p_limit
  ) page;
  return result;
end $inventory$;

create function private.require_device_recovery_access(p_device_id uuid)
returns void language plpgsql security invoker set search_path='' as $gate$
declare actor uuid:=auth.uid(); owner uuid;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  select owner_id into owner from public.devices where id=p_device_id for update;
  if not found or owner is null then raise exception 'device_not_owned' using errcode='42501'; end if;
  if owner<>actor then perform private.require_admin_permission('devices.recover'); end if;
end $gate$;

-- Reuse the existing locked consent, alert cancellation and audit behavior.
alter function public.set_device_location_tracking(uuid,boolean) rename to set_device_location_tracking_with_consent;
alter function public.set_device_location_tracking_with_consent(uuid,boolean) set schema private;
alter function public.set_device_lost(uuid,boolean) rename to set_device_lost_with_consent;
alter function public.set_device_lost_with_consent(uuid,boolean) set schema private;
alter function public.request_device_location_once(uuid) rename to request_device_location_once_with_consent;
alter function public.request_device_location_once_with_consent(uuid) set schema private;

create function public.set_device_location_tracking(p_device_id uuid,p_enabled boolean)
returns void language plpgsql security definer set search_path='' as $tracking$
begin
  perform private.require_device_recovery_access(p_device_id);
  perform private.set_device_location_tracking_with_consent(p_device_id,p_enabled);
end $tracking$;

create function public.set_device_lost(p_device_id uuid,p_is_lost boolean)
returns jsonb language plpgsql security definer set search_path='' as $lost$
begin
  perform private.require_device_recovery_access(p_device_id);
  return private.set_device_lost_with_consent(p_device_id,p_is_lost);
end $lost$;

create function public.request_device_location_once(p_device_id uuid)
returns jsonb language plpgsql security definer set search_path='' as $once$
begin
  perform private.require_device_recovery_access(p_device_id);
  return private.request_device_location_once_with_consent(p_device_id);
end $once$;

revoke all on function private.require_device_recovery_access(uuid),
  private.set_device_location_tracking_with_consent(uuid,boolean),
  private.set_device_lost_with_consent(uuid,boolean),private.request_device_location_once_with_consent(uuid),
  public.set_device_location_tracking(uuid,boolean),public.set_device_lost(uuid,boolean),
  public.request_device_location_once(uuid),public.admin_list_unpaired_devices(integer,uuid)
  from public,anon,authenticated,service_role,amuslate_ai_worker;
grant execute on function public.set_device_location_tracking(uuid,boolean),public.set_device_lost(uuid,boolean),
  public.request_device_location_once(uuid),public.admin_list_unpaired_devices(integer,uuid) to authenticated;


-- preview_connect_four_lobbies

create function public.list_my_connect_four_lobbies(p_limit integer default 50,
  p_before_created_at timestamptz default null,p_before_match_id uuid default null)
returns jsonb language plpgsql stable security definer set search_path='' as $$
declare result jsonb;
begin
  if p_limit is null or p_limit not between 1 and 50
     or (p_before_created_at is null) <> (p_before_match_id is null) then
    raise exception 'invalid_lobby_page' using errcode='22023';
  end if;
  select coalesce(jsonb_agg(lobby order by lobby.created_at desc, lobby.match_id desc),'[]'::jsonb) into result
  from (
    select m.id as match_id, m.created_at, m.version, own.status as seat_status,
      case when own.status='invited' then
        private.get_authoritative_match_seats(m.id)->0->>'display_name' end as invited_by,
      case when m.creator_id=auth.uid() and own.seat_index=0 then
        (select a.username from private.account_details a where a.account_id=opponent.user_id)
      end as invited_username,
      m.creator_id=auth.uid() and own.seat_index=0 and opponent.status='invited' as can_withdraw,
      m.creator_id=auth.uid() and own.seat_index=0 and opponent.status='active' as can_start
    from public.matches m
    join public.match_players own on own.match_id=m.id and own.user_id=auth.uid()
      and not own.is_ai and own.status in ('invited','active')
    join public.match_players opponent on opponent.match_id=m.id and opponent.seat_index=1-own.seat_index
      and not opponent.is_ai
    where m.game_id='connect_four' and m.game_mode='online' and m.status='pending'
      and m.engine_id is null and own.seat_index in (0,1)
      and (p_before_match_id is null or (m.created_at,m.id)<(p_before_created_at,p_before_match_id))
    order by m.created_at desc,m.id desc limit p_limit
  ) lobby;
  return result;
end $$;
create function public.decline_connect_four_invitation(p_match_id uuid)
returns boolean language plpgsql security definer set search_path='' as $$
declare current_status text;
begin
  select m.status into current_status
  from public.matches m
  where m.id=p_match_id and m.game_id='connect_four' and m.game_mode='online'
    and m.engine_id is null and exists (select 1 from public.match_players p
      where p.match_id=m.id and p.user_id=auth.uid() and p.seat_index=1 and not p.is_ai and p.status='invited')
  for update;
  if not found or not exists (select 1 from public.match_players p where p.match_id=p_match_id
     and p.user_id=auth.uid() and p.seat_index=1 and not p.is_ai and p.status='invited') then raise exception 'invitation_unavailable' using errcode='42501'; end if;
  if current_status='cancelled' then return true; end if;
  if current_status<>'pending' then raise exception 'match_not_pending' using errcode='55000'; end if;
  update public.matches set status='cancelled', version=version+1, updated_at=now() where id=p_match_id;
  return true;
end $$;
-- Acceptance and authoritative start take the same match row lock.
create function public.withdraw_connect_four_invitation(p_match_id uuid)
returns boolean language plpgsql security definer set search_path='' as $$
declare current_status text;
begin
  select m.status into current_status from public.matches m
    where m.id=p_match_id and m.creator_id=auth.uid() and m.game_id='connect_four' and m.game_mode='online'
      and exists(select 1 from public.match_players p where p.match_id=m.id and p.seat_index=0
        and p.user_id=auth.uid() and p.status='active' and not p.is_ai)
    for update;
  if not found then raise exception 'invitation_unavailable' using errcode='42501'; end if;
  if not exists(select 1 from public.match_players p where p.match_id=p_match_id and p.seat_index=1
      and p.status='invited' and not p.is_ai) then
    raise exception 'invitation_not_pending' using errcode='55000';
  end if;
  if current_status='cancelled' then return true; end if;
  if current_status<>'pending' then raise exception 'invitation_not_pending' using errcode='55000'; end if;
  update public.matches set status='cancelled',version=version+1,updated_at=now() where id=p_match_id;
  return true;
end $$;
revoke all on function public.withdraw_connect_four_invitation(uuid) from public,anon,authenticated,service_role;
grant execute on function public.withdraw_connect_four_invitation(uuid) to authenticated;
revoke all on function public.list_my_connect_four_lobbies(integer,timestamptz,uuid),public.decline_connect_four_invitation(uuid) from public, anon, service_role;
grant execute on function public.list_my_connect_four_lobbies(integer,timestamptz,uuid),public.decline_connect_four_invitation(uuid) to authenticated;


-- preview_match_messages

create policy legacy_message_rows on public.match_messages as restrictive
  for all to authenticated using (exists (
    select 1 from public.matches m where m.id=match_id and m.engine_id is null
  )) with check (exists (
    select 1 from public.matches m where m.id=match_id and m.engine_id is null
  ));

create function public.read_my_match_messages(p_match_id uuid,
  p_before_created_at timestamptz default null,p_before_id uuid default null,p_limit integer default 50)
returns jsonb language plpgsql stable security definer set search_path='' as $$
declare result jsonb;
begin
  if not exists (
    select 1 from public.matches m join public.match_players p on p.match_id=m.id
    where m.id=p_match_id and m.engine_id='connect_four' and m.game_mode='online'
      and p.user_id=auth.uid() and p.status='active' and not p.is_ai
  ) then raise exception 'match_access_denied' using errcode='42501'; end if;
  if (p_before_created_at is null) <> (p_before_id is null) then
    raise exception 'incomplete_message_cursor' using errcode='22023';
  end if;
  if p_limit is null or p_limit not between 1 and 50 then
    raise exception 'invalid_message_limit' using errcode='22023';
  end if;
  select coalesce(jsonb_agg(page order by page.created_at,page.id),'[]'::jsonb) into result
  from (
    select id,coalesce(body,case quick_reply_code when 'good_move' then 'Good move!'
      when 'congrats' then 'Congrats!' when 'thoughts' then 'Thoughts?' end) as body,
      quick_reply_code,created_at,sender_id=auth.uid() as mine
    from public.match_messages where match_id=p_match_id
    and (p_before_id is null or (created_at,id)<(p_before_created_at,p_before_id))
    order by created_at desc,id desc limit p_limit
  ) page;
  return result;
end $$;

-- A lost acknowledgement can outlive the fifty-message history window.
create function public.has_my_match_message(p_match_id uuid,p_message_id uuid)
returns boolean language sql stable security definer set search_path='' as $$
  select exists (
    select 1 from public.match_messages msg
    join public.matches m on m.id=msg.match_id
    join public.match_players p on p.match_id=m.id and p.user_id=msg.sender_id
    where msg.id=p_message_id and msg.match_id=p_match_id and msg.sender_id=auth.uid()
      and m.engine_id='connect_four' and m.game_mode='online' and p.status='active' and not p.is_ai
  );
$$;

create function public.send_human_match_message(p_match_id uuid,p_message_id uuid,p_body text)
returns uuid language plpgsql security definer set search_path='' as $$
declare actor uuid:=auth.uid(); message text:=btrim(p_body);
begin
  perform 1 from public.matches m join public.match_players p on p.match_id=m.id
    where m.id=p_match_id and m.engine_id='connect_four' and m.game_mode='online'
      and p.user_id=actor and p.status='active' and not p.is_ai for share of m,p;
  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  if message not in ('Good move!','Congrats!','Thoughts?') or message is null or char_length(message) not between 1 and 240 or p_message_id is null then
    raise exception 'invalid_message' using errcode='22023';
  end if;
  if exists (select 1 from public.match_messages where id=p_message_id and match_id=p_match_id
       and sender_id=actor and body=message) then return p_message_id; end if;
  if not exists (select 1 from public.matches where id=p_match_id and status='active')
     or not exists (select 1 from public.match_players where match_id=p_match_id and user_id<>actor
       and not is_ai and status='active') then raise exception 'no_human_opponent' using errcode='55000'; end if;
  insert into public.match_messages(id,match_id,sender_id,body,quick_reply_code)
    values(p_message_id,p_match_id,actor,message,case message when 'Good move!' then 'good_move'
      when 'Congrats!' then 'congrats' when 'Thoughts?' then 'thoughts' end) on conflict(id) do nothing;
  if not found and not exists (select 1 from public.match_messages where id=p_message_id and match_id=p_match_id
      and sender_id=actor and body=message) then raise exception 'message_conflict' using errcode='22023'; end if;
  return p_message_id;
end $$;
revoke all on function public.read_my_match_messages(uuid,timestamptz,uuid,integer),public.has_my_match_message(uuid,uuid),public.send_human_match_message(uuid,uuid,text)
  from public,anon,service_role;
grant execute on function public.read_my_match_messages(uuid,timestamptz,uuid,integer),public.has_my_match_message(uuid,uuid),public.send_human_match_message(uuid,uuid,text)
  to authenticated;


-- preview_human_game_alerts

create table private.human_game_alert_preferences (
  account_id uuid references auth.users(id) on delete cascade,
  event_type text check (event_type in ('invitation','your_turn','message','game_over')),
  channel text check (channel in ('email','sms')),
  primary key(account_id,event_type,channel)
);
create table private.human_game_alert_events (
  account_id uuid not null,
  event_type text not null,
  channel text not null,
  match_id uuid references public.matches(id) on delete cascade,
  event_key text not null,
  created_at timestamptz not null default now(),
  foreign key(account_id,event_type,channel)
    references private.human_game_alert_preferences on delete cascade,
  primary key(account_id,event_type,channel,match_id,event_key)
);
create index human_game_alerts_by_match on private.human_game_alert_events(match_id,event_type);
alter table private.human_game_alert_preferences enable row level security;
alter table private.human_game_alert_events enable row level security;
revoke all on private.human_game_alert_preferences,private.human_game_alert_events from public,anon,authenticated,service_role;

create function public.get_my_human_game_alerts() returns jsonb
language sql stable security definer set search_path='' as $$
  select coalesce(jsonb_agg(jsonb_build_object('event',event_type,'channel',channel)
    order by event_type,channel),'[]'::jsonb)
  from private.human_game_alert_preferences where account_id=auth.uid()
$$;
create function public.set_my_human_game_alert(p_event text,p_channel text,p_enabled boolean) returns boolean
language plpgsql security definer set search_path='' as $$
declare actor uuid:=auth.uid();
begin
  if actor is null then raise exception 'authentication_required' using errcode='42501'; end if;
  if p_event is null or p_event not in ('invitation','your_turn','message','game_over')
     or p_channel is null or p_channel not in ('email','sms') or p_enabled is null then
    raise exception 'invalid_preference' using errcode='22023';
  end if;
  if p_enabled then
    insert into private.human_game_alert_preferences values(actor,p_event,p_channel) on conflict do nothing;
  else
    delete from private.human_game_alert_preferences where account_id=actor and event_type=p_event and channel=p_channel;
  end if;
  return p_enabled;
end $$;

create function private.stage_human_game_alert(p_match uuid,p_recipient uuid,p_event text,p_key text)
returns void language sql security definer set search_path='' as $$
  insert into private.human_game_alert_events(account_id,event_type,channel,match_id,event_key)
  select pref.account_id,p_event,pref.channel,p_match,p_key from private.human_game_alert_preferences pref
  where pref.account_id=p_recipient and pref.event_type=p_event
    and exists(select 1 from public.matches m where m.id=p_match and m.game_mode='online')
    and exists(select 1 from public.match_players p where p.match_id=p_match and p.user_id=p_recipient
      and not p.is_ai and p.status in ('invited','active'))
    and exists(select 1 from public.match_players p where p.match_id=p_match and p.user_id<>p_recipient
      and not p.is_ai and p.status in ('invited','active'))
    and not exists(select 1 from public.match_players p where p.match_id=p_match and p.is_ai)
  for key share of pref
  on conflict do nothing
$$;
create function private.stage_human_game_events() returns trigger
language plpgsql security definer set search_path='' as $$
declare recipient uuid;
begin
  if tg_table_name='match_players' then
    if tg_op='UPDATE' then
      if new.is_ai and not old.is_ai then
        -- The remaining player now faces an AI. Neither seat has a pending human-game alert.
        delete from private.human_game_alert_events where match_id=new.match_id;
      elsif old.status='invited' and new.status<>'invited' then
        delete from private.human_game_alert_events
        where match_id=old.match_id and account_id=old.user_id and event_type='invitation';
      end if;
    elsif new.status='invited' and not new.is_ai then
      perform private.stage_human_game_alert(new.match_id,new.user_id,'invitation',new.seat_index::text);
    end if;
  elsif tg_table_name='match_messages' then
    for recipient in select user_id from public.match_players where match_id=new.match_id
      and status='active' and not is_ai and user_id<>new.sender_id loop
      perform private.stage_human_game_alert(new.match_id,recipient,'message',new.id::text);
    end loop;
  elsif old.status='pending' and new.status='cancelled' then
    delete from private.human_game_alert_events where match_id=new.id and event_type='invitation';
  elsif new.engine_id is not null then
    if old.status='active' and (new.status<>'active' or old.active_seat is distinct from new.active_seat) then
      delete from private.human_game_alert_events where match_id=new.id and event_type='your_turn';
    end if;
    if new.status='active' and (old.status<>new.status or old.active_seat is distinct from new.active_seat) then
      select user_id into recipient from public.match_players where match_id=new.id and seat_index=new.active_seat;
      perform private.stage_human_game_alert(new.id,recipient,'your_turn',new.version::text);
    elsif new.status='completed' and old.status<>new.status then
      for recipient in select user_id from public.match_players where match_id=new.id and status='active' and not is_ai loop
        perform private.stage_human_game_alert(new.id,recipient,'game_over',new.version::text);
      end loop;
    end if;
  end if;
  return null;
end $$;
create trigger stage_invitation after insert or update of status,is_ai on public.match_players for each row execute function private.stage_human_game_events();
create trigger stage_message after insert on public.match_messages for each row execute function private.stage_human_game_events();
create trigger stage_match_event after update of status,active_seat on public.matches for each row execute function private.stage_human_game_events();
revoke all on function private.stage_human_game_alert(uuid,uuid,text,text),private.stage_human_game_events(),
  public.get_my_human_game_alerts(),public.set_my_human_game_alert(text,text,boolean)
  from public,anon,authenticated,service_role;
grant execute on function public.get_my_human_game_alerts(),public.set_my_human_game_alert(text,text,boolean) to authenticated;


-- preview_owner_controls
create function public.get_my_recovery_controls() returns jsonb
language sql stable security definer set search_path='' as $$
  select coalesce(jsonb_agg(jsonb_build_object('id',id,'name',friendly_name,'consent',location_tracking_enabled,
    'lost',is_lost,'requested',request_location_next_wake,'version',location_request_version::text) order by friendly_name,id),'[]'::jsonb)
  from public.devices where owner_id=auth.uid()
$$;
create function public.change_my_recovery_control(p_device_id uuid,p_action text,p_expected_version bigint) returns boolean
language plpgsql security definer set search_path='' as $$
declare current_version bigint;
begin
  select location_request_version into current_version from public.devices
    where id=p_device_id and owner_id=auth.uid() for update;
  if not found then raise exception 'device_not_owned' using errcode='42501'; end if;
  if current_version is distinct from p_expected_version then
    raise exception 'recovery_settings_changed' using errcode='PT409';
  end if;
  case p_action
    when 'enable' then perform public.set_device_location_tracking(p_device_id,true);
    when 'disable' then perform public.set_device_location_tracking(p_device_id,false);
    when 'lost' then perform public.set_device_lost(p_device_id,true);
    when 'found' then perform public.set_device_lost(p_device_id,false);
    when 'once' then perform public.request_device_location_once(p_device_id);
    else raise exception 'invalid_recovery_action' using errcode='22023';
  end case;
  return true;
end $$;
revoke all on function public.get_my_catalog_controls(), public.set_catalog_game_active(text,boolean),
  public.get_my_recovery_controls(),public.change_my_recovery_control(uuid,text,bigint) from public,anon,service_role;
grant execute on function public.get_my_catalog_controls(), public.set_catalog_game_active(text,boolean),
  public.get_my_recovery_controls(),public.change_my_recovery_control(uuid,text,bigint) to authenticated;


-- preview_match_conflicts

create function private.raise_match_http_conflict()
returns void language plpgsql set search_path='' as $$
begin
  raise sqlstate 'PGRST' using
    message='{"code":"40001","message":"stale_match_version","details":null,"hint":null}',
    detail='{"status":409,"headers":{}}';
end $$;
revoke all on function private.raise_match_http_conflict() from public,anon,authenticated,service_role;

create or replace function public.start_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language plpgsql volatile security definer set search_path='' as $$
begin
  return private.start_authoritative_match(p_match_id,p_action_id,p_expected_version);
exception when serialization_failure then
  if sqlerrm <> 'stale_match_version' then raise; end if;
  perform private.raise_match_http_conflict();
end $$;

create or replace function public.apply_authoritative_command(p_match_id uuid,p_action_id uuid,p_expected_version integer,p_command jsonb)
returns jsonb language plpgsql volatile security definer set search_path='' as $$
begin
  return private.apply_authoritative_command(p_match_id,p_action_id,p_expected_version,p_command);
exception when serialization_failure then
  if sqlerrm <> 'stale_match_version' then raise; end if;
  perform private.raise_match_http_conflict();
end $$;

create or replace function public.quit_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language plpgsql volatile security definer set search_path='' as $$
begin
  return private.quit_authoritative_match(p_match_id,p_action_id,p_expected_version);
exception when serialization_failure then
  if sqlerrm <> 'stale_match_version' then raise; end if;
  perform private.raise_match_http_conflict();
end $$;

create or replace function public.cancel_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language plpgsql volatile security definer set search_path='' as $$
begin
  return private.cancel_authoritative_match(p_match_id,p_action_id,p_expected_version);
exception when serialization_failure then
  if sqlerrm <> 'stale_match_version' then raise; end if;
  perform private.raise_match_http_conflict();
end $$;


-- preview_match_list

create or replace function public.list_authoritative_matches(
  p_limit integer default 20,p_before_created_at timestamptz default null,p_before_match_id uuid default null
)
returns jsonb language plpgsql stable security definer set search_path='' as $$
declare actor uuid:=auth.uid(); result jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_limit is null or p_limit not between 1 and 50
     or (p_before_created_at is null)<>(p_before_match_id is null) then
    raise exception 'invalid_match_page' using errcode='22023';
  end if;
  with page as materialized (
    select m.id as match_id,m.game_id,m.status,m.version,m.active_seat,own.seat_index as your_seat,
      m.created_at,m.updated_at
    from public.match_players own join public.matches m on m.id=own.match_id
    where own.user_id=actor and own.status='active' and not own.is_ai and m.engine_id is not null
      and (p_before_match_id is null or (m.created_at,m.id)<(p_before_created_at,p_before_match_id))
    order by m.created_at desc,m.id desc limit p_limit
  )
  select coalesce(jsonb_agg(to_jsonb(page) || jsonb_build_object('opponent_display_name',
    case when game_id='connect_four' then private.get_authoritative_match_seats(match_id)
      ->(1-your_seat)->>'display_name' end)
    order by created_at desc,match_id desc),'[]'::jsonb) into result from page;
  return result;
end $$;
-- Beta-only boundary. Keep normal account preferences private for later release.
insert into public.games(id,title,category,supported_modes,min_players,max_players)
values('connect_four','Connect Four','grid_strategy','{online}',2,2) on conflict do nothing;

revoke execute on function public.submit_move(uuid,integer,jsonb,integer,jsonb),
 public.submit_move_idempotent(uuid,uuid,integer,jsonb,integer,jsonb),
 public.submit_move(uuid,uuid,integer,jsonb,integer,jsonb),
 public.set_my_human_game_alert(text,text,boolean) from public,anon,authenticated;
revoke all on public.matches,public.match_players,public.match_messages,public.match_private_states from public,anon,authenticated;
revoke insert,update,delete on public.profiles from public,anon,authenticated;
grant execute on function public.get_my_account(),public.register_player_account(text,text,text,text),
 public.set_my_display_preference(text),public.find_player_by_username(text),
 public.start_authoritative_match(uuid,uuid,integer),public.apply_authoritative_command(uuid,uuid,integer,jsonb),
 public.quit_authoritative_match(uuid,uuid,integer),public.cancel_authoritative_match(uuid,uuid,integer),
 public.get_authoritative_match(uuid),public.list_authoritative_matches(integer,timestamptz,uuid) to authenticated;

create or replace function private.get_authoritative_match_seats(p_match_id uuid)
returns jsonb language sql stable security invoker set search_path='' as $$
 select jsonb_agg(jsonb_build_object(
  'seat_index',p.seat_index,'status',p.status,'is_ai',p.is_ai or coalesce(r.number=-1,false),
  'ai_tier',case when p.status='active' then p.ai_tier end,
  'display_name',case when p.is_ai then 'Beta Test Bot' else coalesce(r.label,'Player') end
 ) order by p.seat_index)
 from public.match_players p left join private.beta_roster r on r.account_id=p.user_id
 where p.match_id=p_match_id
$$;
create or replace function public.find_player_by_username(p_username text)
returns jsonb language sql stable security definer set search_path='' as $$
 select jsonb_build_object('account_id',r.account_id,'username',r.label,'is_ai',r.number=-1)
 from private.beta_roster r join private.account_details a using(account_id)
 where lower(replace(r.label,' ',''))=lower(replace(p_username,' ',''))
 and exists(select from private.beta_roster where account_id=auth.uid())
$$;

revoke execute on function public.quit_match(uuid,text) from public,anon,authenticated;

-- Guard all voluntary submissions, including the legacy endpoint.
create function private.beta_feedback_guard() returns trigger language plpgsql set search_path='' as $$
begin
 if not exists(select from private.beta_roster where account_id=new.account_id and number>=0)
   then raise exception 'beta_human_required' using errcode='42501'; end if;
 return new;
end $$;
revoke all on function private.beta_feedback_guard() from public,anon,authenticated,service_role;
create trigger beta_feedback_guard before insert on private.beta_feedback for each row execute function private.beta_feedback_guard();

do $$ begin
if has_function_privilege('authenticated','public.submit_move(uuid,uuid,int,jsonb,int,jsonb)','execute') or
has_function_privilege('anon','public.create_match(uuid,text,text,uuid[])','execute') or
has_table_privilege('authenticated','public.match_players','select') then raise exception 'grant error'; end if;
end $$;
