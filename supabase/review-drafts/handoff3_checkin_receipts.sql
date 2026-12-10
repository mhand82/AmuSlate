-- Disposable review draft. Apply after handoff3_checkin_ingest_safeguards.sql.
begin;

alter table public.devices add column location_directive_id uuid not null default gen_random_uuid();
revoke select (location_directive_id), update (location_directive_id) on public.devices from anon, authenticated;

create function private.rotate_device_location_directive()
returns trigger language plpgsql set search_path = ''
as $$
begin
  if (new.location_tracking_enabled, new.is_lost, new.request_location_next_wake, new.credential_hash)
      is distinct from
     (old.location_tracking_enabled, old.is_lost, old.request_location_next_wake, old.credential_hash) then
    new.location_directive_id := gen_random_uuid();
  end if;
  return new;
end;
$$;
revoke all on function private.rotate_device_location_directive() from public, anon, authenticated;
create trigger rotate_device_location_directive
  before update of location_tracking_enabled, is_lost, request_location_next_wake, credential_hash
  on public.devices for each row execute function private.rotate_device_location_directive();

create function public.device_checkin_authorize_v2(p_device_id uuid, p_device_token text)
returns jsonb language sql stable security definer set search_path = ''
as $$
  select jsonb_build_object('location_directive_id', location_directive_id,
    'is_lost', is_lost, 'silent', true,
    'location_tracking_enabled', location_tracking_enabled,
    'request_location_next_wake', request_location_next_wake)
    from public.devices where id = p_device_id and credential_hash =
      encode(extensions.digest(coalesce(p_device_token, ''), 'sha256'), 'hex')
$$;
revoke all on function public.device_checkin_authorize_v2(uuid,text) from public, anon, authenticated;
grant execute on function public.device_checkin_authorize_v2(uuid,text) to service_role;

create table private.device_checkin_receipts (
  device_id uuid not null references public.devices(id) on delete cascade,
  submission_id uuid not null,
  request_digest bytea not null,
  receipt jsonb not null,
  expires_at timestamptz not null,
  primary key (device_id, submission_id)
);
alter table private.device_checkin_receipts enable row level security;
revoke all on private.device_checkin_receipts from public, anon, authenticated, service_role;
create index on private.device_checkin_receipts (device_id, expires_at);

create function public.record_device_checkin_v2(
  p_device_id uuid, p_device_token text, p_submission_id uuid,
  p_observed_at timestamptz, p_battery_pct integer, p_wifi_aps jsonb,
  p_resolved_location jsonb default null, p_scan_completed boolean default false,
  p_location_directive_id uuid default null
) returns jsonb
language plpgsql security definer set search_path = ''
as $$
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
      current_scan and coalesce(p_scan_completed, false));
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
$$;

revoke all on function public.record_device_checkin_v2(uuid,text,uuid,timestamptz,integer,jsonb,jsonb,boolean,uuid)
  from public, anon, authenticated;
grant execute on function public.record_device_checkin_v2(uuid,text,uuid,timestamptz,integer,jsonb,jsonb,boolean,uuid)
  to service_role;

commit;
