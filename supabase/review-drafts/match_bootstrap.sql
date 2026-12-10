-- NONDEPLOYABLE DEVELOPMENT DRAFT; isolated CI only.
-- Apply after match_seat_invariants.sql. Human invitation bootstrap only.
-- No game starts here: authoritative initialization/start is a release gate.
begin;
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
  select exists(select 1 from public.profiles p where p.id = p_user_id)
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
commit;
