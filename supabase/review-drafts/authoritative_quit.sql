-- NONDEPLOYABLE DEVELOPMENT DRAFT; isolated CI only. No public RPC or AI worker.
begin;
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
commit;
