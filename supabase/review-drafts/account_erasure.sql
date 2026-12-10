-- NONDEPLOYABLE DEVELOPMENT DRAFT. Isolated CI Auth hard-deletion hook.
begin;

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
commit;
