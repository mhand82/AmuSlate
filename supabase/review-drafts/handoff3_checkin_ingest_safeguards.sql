-- Disposable review draft. Apply after the base device check-in migration.
begin;

alter function public.record_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean)
  set schema private;
revoke all on function private.record_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean)
  from public, anon, authenticated, service_role;

create function public.record_device_checkin(
  p_device_id uuid, p_device_token text, p_observed_at timestamptz,
  p_battery_pct integer, p_wifi_aps jsonb, p_nearby_units jsonb default null,
  p_resolved_location jsonb default null, p_scan_completed boolean default false
) returns jsonb
language plpgsql security definer set search_path = ''
as $$
declare
  can_record_scan boolean;
  has_observations boolean := false;
begin
  -- Use the same row lock as the underlying ingest so opt-out and Mark Found
  -- cannot take effect between this check and persistence.
  select location_tracking_enabled and (is_lost or request_location_next_wake)
    into can_record_scan
    from public.devices where id = p_device_id for update;

  if can_record_scan is true and jsonb_typeof(p_wifi_aps) = 'array' then
    has_observations := jsonb_array_length(p_wifi_aps) > 0;
  end if;

  return private.record_device_checkin(
    p_device_id, p_device_token, p_observed_at, p_battery_pct,
    case when can_record_scan is true then p_wifi_aps else '[]'::jsonb end,
    null,
    case when has_observations then p_resolved_location else null end,
    has_observations and coalesce(p_scan_completed, false)
  );
end;
$$;

revoke all on function public.record_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean)
  from public, anon, authenticated;
grant execute on function public.record_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean)
  to service_role;

commit;
