-- Amuslate device ownership, trusted check-ins, location alerts, and match RPCs.
-- Additive migration: preserves the initial schema and existing data.
create extension if not exists pgcrypto;

-- ---------------------------------------------------------------------
-- Device ownership, claim bootstrap, and location state
-- ---------------------------------------------------------------------
alter table public.devices
  add column if not exists owner_id uuid references public.profiles(id) on delete set null,
  add column if not exists claim_code_hash text,
  add column if not exists credential_hash text,
  add column if not exists credential_issued_at timestamptz,
  add column if not exists last_location_lat double precision,
  add column if not exists last_location_lon double precision,
  add column if not exists last_location_accuracy_m double precision,
  add column if not exists last_location_confidence double precision,
  add column if not exists last_location_provider text,
  add column if not exists last_location_observed_at timestamptz,
  add column if not exists candidate_location_lat double precision,
  add column if not exists candidate_location_lon double precision,
  add column if not exists candidate_location_count smallint not null default 0,
  add column if not exists candidate_location_last_seen_at timestamptz;

create index if not exists idx_devices_owner_id on public.devices(owner_id);
create index if not exists idx_devices_lost_pending on public.devices(is_lost, request_location_next_wake)
  where is_lost = true or request_location_next_wake = true;

-- Private operational records are not directly accessible through the Data API.
create table if not exists public.device_location_events (
  id uuid primary key default gen_random_uuid(),
  device_id uuid not null references public.devices(id) on delete cascade,
  owner_id uuid not null references public.profiles(id) on delete cascade,
  event_type text not null check (event_type in ('first_fix', 'location_changed')),
  latitude double precision not null check (latitude between -90 and 90),
  longitude double precision not null check (longitude between -180 and 180),
  accuracy_m double precision,
  confidence double precision not null check (confidence between 0 and 1),
  provider text not null,
  observed_at timestamptz not null,
  dedupe_key text not null unique,
  created_at timestamptz not null default now()
);

create table if not exists public.device_alert_outbox (
  id uuid primary key default gen_random_uuid(),
  event_id uuid not null unique references public.device_location_events(id) on delete cascade,
  device_id uuid not null references public.devices(id) on delete cascade,
  owner_id uuid not null references public.profiles(id) on delete cascade,
  status text not null default 'pending' check (status in ('pending', 'sending', 'delivered', 'failed')),
  attempts smallint not null default 0 check (attempts between 0 and 10),
  claimed_at timestamptz,
  next_attempt_at timestamptz not null default now(),
  last_error text,
  delivered_at timestamptz,
  created_at timestamptz not null default now()
);

create table if not exists public.device_audit_events (
  id uuid primary key default gen_random_uuid(),
  device_id uuid not null references public.devices(id) on delete cascade,
  owner_id uuid references public.profiles(id) on delete set null,
  actor_id uuid references public.profiles(id) on delete set null,
  action text not null check (action in (
    'claimed', 'tracking_enabled', 'tracking_disabled',
    'marked_lost', 'marked_found', 'location_first_fix',
    'location_changed', 'credential_rotated'
  )),
  metadata jsonb not null default '{}'::jsonb,
  created_at timestamptz not null default now()
);

alter table public.devices enable row level security;
alter table public.device_checkins enable row level security;
alter table public.device_location_events enable row level security;
alter table public.device_alert_outbox enable row level security;
alter table public.device_audit_events enable row level security;

create index if not exists idx_device_location_events_owner_time
  on public.device_location_events(owner_id, created_at desc);
create index if not exists idx_device_alert_outbox_pending
  on public.device_alert_outbox(next_attempt_at, created_at)
  where status = 'pending';
create index if not exists idx_device_audit_events_device_time
  on public.device_audit_events(device_id, created_at desc);

revoke all on public.device_location_events, public.device_alert_outbox, public.device_audit_events
  from public, anon, authenticated;
grant select on public.device_location_events, public.device_audit_events to authenticated;

-- Existing broad table grants are narrowed: credentials and raw check-in data are never
-- selectable or directly writable by website clients.
revoke all on public.devices from anon, authenticated;
grant select (id, hardware_uid, friendly_name, owner_id, location_tracking_enabled,
              is_lost, request_location_next_wake, last_resolved_zone, last_seen_at, created_at)
  on public.devices to authenticated;

drop policy if exists devices_owner_select_policy on public.devices;
create policy devices_owner_select_policy on public.devices
  for select to authenticated
  using (owner_id = (select auth.uid()) or (select private.is_admin()));

drop policy if exists device_location_events_owner_select on public.device_location_events;
create policy device_location_events_owner_select on public.device_location_events
  for select to authenticated
  using (owner_id = (select auth.uid()) or (select private.is_admin()));

drop policy if exists device_audit_events_owner_select on public.device_audit_events;
create policy device_audit_events_owner_select on public.device_audit_events
  for select to authenticated
  using (owner_id = (select auth.uid()) or (select private.is_admin()));

-- Raw check-ins remain service-role-only. Owners see normalized events, not raw BSSIDs.
revoke all on public.device_checkins from anon, authenticated;

-- ---------------------------------------------------------------------
-- Owner-facing device RPCs
-- ---------------------------------------------------------------------
create or replace function public.claim_device(
  p_hardware_uid text,
  p_claim_code text,
  p_friendly_name text default null
)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_uid uuid := auth.uid();
  v_device public.devices%rowtype;
  v_token text;
begin
  if v_uid is null then raise exception 'authentication_required' using errcode = '28000'; end if;
  if length(coalesce(p_hardware_uid, '')) not between 4 and 128
     or length(coalesce(p_claim_code, '')) not between 16 and 256 then
    raise exception 'invalid_claim_input' using errcode = '22023';
  end if;

  v_token := encode(extensions.gen_random_bytes(32), 'hex');
  update public.devices d
     set owner_id = v_uid,
         friendly_name = coalesce(nullif(btrim(p_friendly_name), ''), d.friendly_name),
         credential_hash = encode(extensions.digest(v_token, 'sha256'), 'hex'),
         credential_issued_at = now(),
         claim_code_hash = null
   where d.hardware_uid = p_hardware_uid
     and d.owner_id is null
     and d.claim_code_hash = encode(extensions.digest(p_claim_code, 'sha256'), 'hex')
   returning d.* into v_device;

  if not found then raise exception 'device_claim_failed' using errcode = '42501'; end if;

  insert into public.device_audit_events(device_id, owner_id, actor_id, action)
  values (v_device.id, v_uid, v_uid, 'claimed');

  return jsonb_build_object('device_id', v_device.id, 'device_token', v_token);
end;
$$;

create or replace function public.set_device_location_tracking(
  p_device_id uuid,
  p_enabled boolean
)
returns void
language plpgsql
security definer
set search_path = ''
as $$
declare v_uid uuid := auth.uid(); v_owner uuid;
begin
  if v_uid is null then raise exception 'authentication_required' using errcode = '28000'; end if;
  if p_enabled is null then raise exception 'invalid_tracking_setting' using errcode = '22023'; end if;
  select owner_id into v_owner from public.devices where id = p_device_id for update;
  if not found or (v_owner is distinct from v_uid and not (select private.is_admin())) then
    raise exception 'device_not_owned' using errcode = '42501';
  end if;

  update public.devices
     set location_tracking_enabled = p_enabled,
         request_location_next_wake = case when p_enabled then request_location_next_wake else false end
   where id = p_device_id;

  insert into public.device_audit_events(device_id, owner_id, actor_id, action)
  values (p_device_id, v_owner, v_uid, case when p_enabled then 'tracking_enabled' else 'tracking_disabled' end);
end;
$$;

create or replace function public.set_device_lost(
  p_device_id uuid,
  p_is_lost boolean
)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_uid uuid := auth.uid();
  v_device public.devices%rowtype;
begin
  if v_uid is null then raise exception 'authentication_required' using errcode = '28000'; end if;
  if p_is_lost is null then raise exception 'invalid_lost_setting' using errcode = '22023'; end if;
  select * into v_device from public.devices where id = p_device_id for update;
  if not found or (v_device.owner_id is distinct from v_uid and not (select private.is_admin())) then
    raise exception 'device_not_owned' using errcode = '42501';
  end if;

  if p_is_lost and not v_device.location_tracking_enabled then
    raise exception 'location_tracking_opt_out' using errcode = '23514',
      hint = 'Enable location tracking explicitly before requesting a lost-device location.';
  end if;

  if p_is_lost then
    update public.devices
       set is_lost = true,
           request_location_next_wake = case when v_device.is_lost then v_device.request_location_next_wake else true end
     where id = p_device_id;
    if not v_device.is_lost then
      insert into public.device_audit_events(device_id, owner_id, actor_id, action)
      values (p_device_id, v_device.owner_id, v_uid, 'marked_lost');
    end if;
  else
    update public.devices set is_lost = false, request_location_next_wake = false
     where id = p_device_id;
    if v_device.is_lost then
      insert into public.device_audit_events(device_id, owner_id, actor_id, action)
      values (p_device_id, v_device.owner_id, v_uid, 'marked_found');
    end if;
  end if;

  return jsonb_build_object(
    'device_id', p_device_id,
    'is_lost', p_is_lost,
    'request_location_next_wake', case when p_is_lost then (not v_device.is_lost or v_device.request_location_next_wake) else false end,
    'location_tracking_enabled', v_device.location_tracking_enabled
  );
end;
$$;

-- ---------------------------------------------------------------------
-- Device-authenticated service RPCs (called only by trusted Edge Functions)
-- ---------------------------------------------------------------------
create or replace function public.device_checkin_authorize(
  p_device_id uuid,
  p_device_token text
)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare v_device public.devices%rowtype;
begin
  select * into v_device from public.devices where id = p_device_id;
  if not found or v_device.credential_hash is null
     or v_device.credential_hash <> encode(extensions.digest(coalesce(p_device_token, ''), 'sha256'), 'hex') then
    raise exception 'device_auth_failed' using errcode = '28000';
  end if;

  return jsonb_build_object(
    'device_id', v_device.id,
    'owner_id', v_device.owner_id,
    'location_tracking_enabled', v_device.location_tracking_enabled,
    'is_lost', v_device.is_lost,
    'request_location_next_wake', v_device.request_location_next_wake
  );
end;
$$;

create or replace function public.record_device_checkin(
  p_device_id uuid,
  p_device_token text,
  p_observed_at timestamptz,
  p_battery_pct integer,
  p_wifi_aps jsonb,
  p_nearby_units jsonb default null,
  p_resolved_location jsonb default null,
  p_scan_completed boolean default false
)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_device public.devices%rowtype;
  v_lat double precision;
  v_lon double precision;
  v_accuracy double precision;
  v_confidence double precision;
  v_provider text;
  v_event_type text;
  v_event_id uuid;
  v_distance double precision;
  v_candidate_distance double precision;
  v_changed boolean := false;
  v_checkin_id uuid;
begin
  select * into v_device from public.devices where id = p_device_id for update;
  if not found or v_device.credential_hash is null
     or v_device.credential_hash <> encode(extensions.digest(coalesce(p_device_token, ''), 'sha256'), 'hex') then
    raise exception 'device_auth_failed' using errcode = '28000';
  end if;

  if p_observed_at is null or p_observed_at < now() - interval '14 days'
     or p_observed_at > now() + interval '10 minutes' then
    raise exception 'invalid_observation_timestamp' using errcode = '22023';
  end if;
  if p_battery_pct is not null and p_battery_pct not between 0 and 100 then
    raise exception 'invalid_battery_pct' using errcode = '22023';
  end if;
  if jsonb_typeof(coalesce(p_wifi_aps, '[]'::jsonb)) <> 'array' then
    raise exception 'invalid_wifi_scan' using errcode = '22023';
  end if;
  if jsonb_array_length(coalesce(p_wifi_aps, '[]'::jsonb)) > 16 then
    raise exception 'invalid_wifi_scan' using errcode = '22023';
  end if;
  if p_nearby_units is not null then
    if jsonb_typeof(p_nearby_units) <> 'array' then
      raise exception 'invalid_nearby_units' using errcode = '22023';
    end if;
    if jsonb_array_length(p_nearby_units) > 16 then
      raise exception 'invalid_nearby_units' using errcode = '22023';
    end if;
  end if;

  insert into public.device_checkins(device_id, battery_pct, wifi_aps, nearby_units, checked_in_at)
  values (
    p_device_id,
    p_battery_pct,
    case when v_device.location_tracking_enabled and (v_device.is_lost or v_device.request_location_next_wake) then coalesce(p_wifi_aps, '[]'::jsonb) else '[]'::jsonb end,
    p_nearby_units,
    p_observed_at
  ) returning id into v_checkin_id;

  -- An opt-out is absolute: discard location inputs and do not queue/resolve scans.
  if v_device.location_tracking_enabled and (v_device.is_lost or v_device.request_location_next_wake) and p_resolved_location is not null then
    v_lat := (p_resolved_location->>'lat')::double precision;
    v_lon := (p_resolved_location->>'lon')::double precision;
    v_accuracy := nullif(p_resolved_location->>'accuracy_m', '')::double precision;
    v_confidence := nullif(p_resolved_location->>'confidence', '')::double precision;
    v_provider := nullif(p_resolved_location->>'provider', '');

    if v_lat between -90 and 90 and v_lon between -180 and 180
       and v_confidence between 0.70 and 1.0
       and v_accuracy is not null and v_accuracy > 0 and v_accuracy <= 1000
       and v_provider is not null and length(v_provider) <= 80 then

      if v_device.last_location_lat is null then
        v_event_type := 'first_fix';
        v_changed := true;
      else
        -- Haversine distance from the last accepted location (meters).
        v_distance := 6371000 * 2 * asin(sqrt(
          power(sin(radians(v_lat - v_device.last_location_lat) / 2), 2) +
          cos(radians(v_device.last_location_lat)) * cos(radians(v_lat)) *
          power(sin(radians(v_lon - v_device.last_location_lon) / 2), 2)
        ));

        if v_distance >= greatest(250, coalesce(v_accuracy, 0) + coalesce(v_device.last_location_accuracy_m, 0)) then
          if v_device.candidate_location_lat is not null then
            v_candidate_distance := 6371000 * 2 * asin(sqrt(
              power(sin(radians(v_lat - v_device.candidate_location_lat) / 2), 2) +
              cos(radians(v_device.candidate_location_lat)) * cos(radians(v_lat)) *
              power(sin(radians(v_lon - v_device.candidate_location_lon) / 2), 2)
            ));
          end if;

          if v_device.candidate_location_lat is not null
             and v_candidate_distance <= 150
             and v_device.candidate_location_count >= 1 then
            v_event_type := 'location_changed';
            v_changed := true;
          else
            update public.devices
               set candidate_location_lat = v_lat,
                   candidate_location_lon = v_lon,
                   candidate_location_count = 1,
                   candidate_location_last_seen_at = p_observed_at
             where id = p_device_id;
          end if;
        else
          update public.devices
             set candidate_location_lat = null,
                 candidate_location_lon = null,
                 candidate_location_count = 0,
                 candidate_location_last_seen_at = null
           where id = p_device_id;
        end if;
      end if;

      if v_changed then
        update public.devices
           set last_location_lat = v_lat,
               last_location_lon = v_lon,
               last_location_accuracy_m = v_accuracy,
               last_location_confidence = v_confidence,
               last_location_provider = v_provider,
               last_location_observed_at = p_observed_at,
               last_resolved_zone = round(v_lat::numeric, 3)::text || ',' || round(v_lon::numeric, 3)::text,
               candidate_location_lat = null,
               candidate_location_lon = null,
               candidate_location_count = 0,
               candidate_location_last_seen_at = null
         where id = p_device_id;

        insert into public.device_location_events(
          device_id, owner_id, event_type, latitude, longitude, accuracy_m,
          confidence, provider, observed_at, dedupe_key
        ) values (
          p_device_id, v_device.owner_id, v_event_type, v_lat, v_lon, v_accuracy,
          v_confidence, v_provider, p_observed_at,
          p_device_id::text || ':' || v_event_type || ':' || p_observed_at::text
        )
        on conflict (dedupe_key) do nothing
        returning id into v_event_id;

        if v_event_id is not null then
          insert into public.device_alert_outbox(event_id, device_id, owner_id)
          values (v_event_id, p_device_id, v_device.owner_id);
          insert into public.device_audit_events(device_id, owner_id, action, metadata)
          values (p_device_id, v_device.owner_id,
            case when v_event_type = 'first_fix' then 'location_first_fix' else 'location_changed' end,
            jsonb_build_object('event_id', v_event_id, 'confidence', v_confidence, 'provider', v_provider));
        end if;
      end if;
    end if;
  end if;

  update public.devices
     set last_seen_at = now(),
         request_location_next_wake = case
           when v_device.location_tracking_enabled and p_scan_completed then false
           else request_location_next_wake
         end
   where id = p_device_id;

  update public.device_checkins
     set resolved_location = case when v_device.location_tracking_enabled then p_resolved_location else null end,
         location_changed = v_changed
   where id = v_checkin_id;

  return jsonb_build_object(
    'checkin_id', v_checkin_id,
    'location_changed', v_changed,
    'location_event_type', v_event_type,
    'directives', jsonb_build_object(
      'is_lost', v_device.is_lost,
      'location_tracking_enabled', v_device.location_tracking_enabled,
      'request_location_next_wake', case
        when v_device.location_tracking_enabled and p_scan_completed then false
        else v_device.request_location_next_wake
      end,
      'silent', true
    )
  );
end;
$$;

create or replace function public.claim_pending_location_alerts(p_limit integer default 20)
returns table (
  outbox_id uuid,
  event_id uuid,
  device_id uuid,
  owner_id uuid,
  event_type text,
  latitude double precision,
  longitude double precision,
  accuracy_m double precision,
  confidence double precision,
  provider text,
  observed_at timestamptz
)
language plpgsql
security definer
set search_path = ''
as $$
begin
  update public.device_alert_outbox
     set status = case when attempts >= 5 then 'failed' else 'pending' end,
         claimed_at = null
   where status = 'sending' and claimed_at < now() - interval '10 minutes';

  return query
  with picked as (
    select o.id
      from public.device_alert_outbox o
     where o.status = 'pending'
       and o.next_attempt_at <= now()
       and o.attempts < 5
     order by o.created_at
     limit greatest(1, least(coalesce(p_limit, 20), 100))
     for update skip locked
  ),
  claimed as (
    update public.device_alert_outbox o
       set status = 'sending', attempts = attempts + 1, claimed_at = now()
      from picked
     where o.id = picked.id
     returning o.*
  )
  select c.id, e.id, e.device_id, e.owner_id, e.event_type, e.latitude,
         e.longitude, e.accuracy_m, e.confidence, e.provider, e.observed_at
    from claimed c
    join public.device_location_events e on e.id = c.event_id;
end;
$$;

create or replace function public.mark_location_alert_delivered(
  p_outbox_id uuid,
  p_success boolean,
  p_error text default null
)
returns void
language plpgsql
security definer
set search_path = ''
as $$
begin
  update public.device_alert_outbox
     set status = case when p_success then 'delivered'
                       when attempts >= 5 then 'failed'
                       else 'pending' end,
         next_attempt_at = now() + interval '5 minutes',
         last_error = case when p_success then null else left(coalesce(p_error, 'delivery_failed'), 500) end,
         delivered_at = case when p_success then now() else null end,
         claimed_at = null
   where id = p_outbox_id and status = 'sending';
end;
$$;

-- ---------------------------------------------------------------------
-- Version-locked match moves and quit/substitution rules
-- ---------------------------------------------------------------------
revoke update on public.matches, public.match_players from authenticated;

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
  if not found then raise exception 'match_not_found' using errcode = 'P0002'; end if;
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
  if not found then raise exception 'match_not_found' using errcode = 'P0002'; end if;
  if v_match.status not in ('pending', 'active') then raise exception 'match_not_joinable' using errcode = '55000'; end if;

  select * into v_player from public.match_players
   where match_id = p_match_id and user_id = auth.uid() and status in ('invited', 'active')
   order by seat_index limit 1 for update;
  if not found then raise exception 'not_a_match_player' using errcode = '42501'; end if;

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

-- ---------------------------------------------------------------------
-- Explicit privilege boundaries
-- ---------------------------------------------------------------------
revoke all on function public.claim_device(text, text, text) from public, anon;
revoke all on function public.set_device_location_tracking(uuid, boolean) from public, anon;
revoke all on function public.set_device_lost(uuid, boolean) from public, anon;
grant execute on function public.claim_device(text, text, text) to authenticated;
grant execute on function public.set_device_location_tracking(uuid, boolean) to authenticated;
grant execute on function public.set_device_lost(uuid, boolean) to authenticated;

revoke all on function public.device_checkin_authorize(uuid, text) from public, anon, authenticated;
revoke all on function public.record_device_checkin(uuid, text, timestamptz, integer, jsonb, jsonb, jsonb, boolean)
  from public, anon, authenticated;
revoke all on function public.claim_pending_location_alerts(integer) from public, anon, authenticated;
revoke all on function public.mark_location_alert_delivered(uuid, boolean, text) from public, anon, authenticated;
grant execute on function public.device_checkin_authorize(uuid, text) to service_role;
grant execute on function public.record_device_checkin(uuid, text, timestamptz, integer, jsonb, jsonb, jsonb, boolean)
  to service_role;
grant execute on function public.claim_pending_location_alerts(integer) to service_role;
grant execute on function public.mark_location_alert_delivered(uuid, boolean, text) to service_role;

revoke all on function public.submit_move(uuid, integer, jsonb, integer, jsonb) from public, anon;
revoke all on function public.quit_match(uuid, text) from public, anon;
grant execute on function public.submit_move(uuid, integer, jsonb, integer, jsonb) to authenticated;
grant execute on function public.quit_match(uuid, text) to authenticated;

-- Keep internal tables inaccessible even if a future grant is added accidentally.
revoke all on public.device_alert_outbox from public, anon, authenticated;
