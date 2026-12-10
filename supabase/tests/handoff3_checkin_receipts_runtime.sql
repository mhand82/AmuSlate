begin;
insert into auth.users(id) values ('78000000-0000-4000-8000-000000000002');
insert into public.profiles(id, display_name)
values ('78000000-0000-4000-8000-000000000002', 'Check-in receipt fixture');
insert into public.devices(id, hardware_uid, friendly_name, owner_id, credential_hash,
                           location_tracking_enabled, request_location_next_wake)
values ('78100000-0000-4000-8000-000000000002', 'h3-receipts-audit', 'Receipt fixture',
        '78000000-0000-4000-8000-000000000002',
        encode(extensions.digest(repeat('a', 40), 'sha256'), 'hex'), true, true);
do $$
declare
  device constant uuid := '78100000-0000-4000-8000-000000000002';
  submission constant uuid := '78200000-0000-4000-8000-000000000002';
  token constant text := repeat('a', 40);
  observed constant timestamptz := now();
  seen jsonb;
  replay jsonb;
  previous_directive uuid;
  current_directive uuid;
  saved public.device_checkins%rowtype;
begin
  seen := public.record_device_checkin_v2(device, token, submission, observed, 80, '[]');
  update public.devices set location_tracking_enabled = false, request_location_next_wake = false where id = device;
  replay := public.record_device_checkin_v2(device, token, submission, observed, 80, '[]');
  if seen->'receipt' is distinct from replay->'receipt' or
     (replay->'directives'->>'location_tracking_enabled')::boolean is distinct from false or
     (select count(*) from public.device_checkins where device_id = device) <> 1 then
    raise exception 'Retry changed the receipt, duplicated storage or returned stale consent';
  end if;
  previous_directive := (seen->'directives'->>'location_directive_id')::uuid;
  update public.devices set location_tracking_enabled = true, request_location_next_wake = true where id = device;
  current_directive := (public.device_checkin_authorize_v2(device, token)->>'location_directive_id')::uuid;
  replay := public.record_device_checkin_v2(device, token, gen_random_uuid(), observed, 80,
    '[{"bssid":"02:00:00:00:00:01","rssi_dbm":-40}]', null, true, previous_directive);
  select * into strict saved from public.device_checkins where id = (replay->'receipt'->>'checkin_id')::uuid;
  if saved.wifi_aps is distinct from '[]'::jsonb
     or (replay->'directives'->>'request_location_next_wake')::boolean is distinct from true
     or current_directive is null or current_directive = previous_directive then
    raise exception 'An old scan was stored or consumed the replacement directive';
  end if;
  begin
    perform public.record_device_checkin_v2(device, token, submission, observed, 81, '[]');
    raise exception 'Changed payload accepted for the same submission';
  exception when invalid_parameter_value then null;
  end;
  update public.devices set credential_hash = encode(extensions.digest(repeat('b', 40), 'sha256'), 'hex')
   where id = device;
  begin
    perform public.record_device_checkin_v2(device, token, submission, observed, 80, '[]');
    raise exception 'Revoked token received a cached receipt';
  exception when sqlstate '28000' then null;
  end;
  begin
    perform public.record_device_checkin_v2(device, repeat('b', 40), submission, observed, 80, '[]');
    raise exception 'Replacement credential inherited the previous receipt';
  exception when invalid_parameter_value then null;
  end;
  if has_function_privilege('authenticated',
    'public.record_device_checkin_v2(uuid,text,uuid,timestamptz,integer,jsonb,jsonb,boolean,uuid)', 'EXECUTE') then
    raise exception 'Player role can execute the service-only check-in';
  end if;
end;
$$;
rollback;
