-- NONDEPLOYABLE DEVELOPMENT DRAFT. Apply with the matching Edge Functions.
begin;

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

alter function public.record_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean) set schema private;
alter function private.record_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean)
  rename to record_authorized_device_checkin;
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
commit;
