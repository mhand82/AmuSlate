-- NONDEPLOYABLE DEVELOPMENT DRAFT. Pair with the matching Edge and client contracts.
begin;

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
update public.devices set claim_code_hash=null where claim_code_hash is not null;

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
commit;
