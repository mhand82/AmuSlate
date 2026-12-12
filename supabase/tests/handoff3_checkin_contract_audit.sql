-- Disposable database only. Apply the two Handoff 1 base migrations first.
begin;

create temporary table handoff3_audit_results (finding text not null) on commit drop;

insert into auth.users(id) values ('78000000-0000-4000-8000-000000000001');
insert into public.profiles(id, display_name)
values ('78000000-0000-4000-8000-000000000001', 'Handoff 3 check-in fixture');
insert into public.devices(id, hardware_uid, friendly_name, owner_id, credential_hash,
                           location_tracking_enabled, is_lost, request_location_next_wake)
values ('78100000-0000-4000-8000-000000000001', 'h3-contract-audit', 'Check-in fixture',
        '78000000-0000-4000-8000-000000000001',
        encode(extensions.digest(repeat('a', 40), 'sha256'), 'hex'), true, false, false);

do $$
declare
  device constant uuid := '78100000-0000-4000-8000-000000000001';
  token constant text := repeat('a', 40);
  observed constant timestamptz := now();
  scan constant jsonb := '[{"bssid":"02:00:00:00:00:01","rssi_dbm":-40}]';
  fixture_location constant jsonb :=
    '{"lat":0,"lon":0,"accuracy_m":40,"confidence":0.95,"provider":"fixture"}';
  ack jsonb;
  retry jsonb;
  saved public.device_checkins%rowtype;
begin
  -- Consent can remain enabled after Mark Found. A delayed report should
  -- discard location data once the active directive has been cancelled.
  ack := public.record_device_checkin(device, token, observed, 80, scan,
                                        null, fixture_location, true);
  select * into strict saved from public.device_checkins where id = (ack->>'checkin_id')::uuid;
  if saved.wifi_aps = '[]'::jsonb and
     not exists (select 1 from public.device_location_events where device_id = device) then
    insert into handoff3_audit_results values ('PASS cancelled report did not retain raw Wi-Fi or create a location event');
  else
    insert into handoff3_audit_results values ('GAP cancelled report retained raw Wi-Fi or created a location event');
  end if;
  if saved.resolved_location is null then
    insert into handoff3_audit_results values ('PASS cancelled report discarded resolved location');
  else
    insert into handoff3_audit_results values ('GAP cancelled report retained resolved location');
  end if;

  -- Disabled consent must not allow nearby-peer sightings to enter storage.
  update public.devices set location_tracking_enabled = false where id = device;
  ack := public.record_device_checkin(device, token, observed, 80, scan,
                                        '[{"fixture":true}]', fixture_location, true);
  select * into strict saved from public.device_checkins where id = (ack->>'checkin_id')::uuid;
  if saved.wifi_aps = '[]'::jsonb and saved.resolved_location is null then
    insert into handoff3_audit_results values ('PASS opt-out discarded raw Wi-Fi and resolved location');
  else
    insert into handoff3_audit_results values ('GAP opt-out retained location data');
  end if;
  if saved.nearby_units is null or saved.nearby_units = '[]'::jsonb then
    insert into handoff3_audit_results values ('PASS nearby sightings were discarded');
  else
    insert into handoff3_audit_results values ('GAP nearby sightings were retained while opted out');
  end if;

  ack := public.record_device_checkin(device, token, observed, 80, '[]'::jsonb);
  retry := public.record_device_checkin(device, token, observed, 80, '[]'::jsonb);
  if ack->>'checkin_id' = retry->>'checkin_id' then
    insert into handoff3_audit_results values ('PASS check-in retry returned the original receipt');
  else
    insert into handoff3_audit_results values ('GAP identical check-in retry created a second receipt');
  end if;

  update public.devices set location_tracking_enabled = true, request_location_next_wake = true
   where id = device;
  ack := public.record_device_checkin(device, token, observed, 80, '[]'::jsonb, null, null, false);
  if (ack->'directives'->>'request_location_next_wake')::boolean is true then
    insert into handoff3_audit_results values ('PASS heartbeat without a completed scan kept the pending request');
  else
    insert into handoff3_audit_results values ('GAP heartbeat cleared the pending request');
  end if;
  ack := public.record_device_checkin(device, token, observed, 80, '[]'::jsonb, null, null, true);
  if (ack->'directives'->>'request_location_next_wake')::boolean is true then
    insert into handoff3_audit_results values ('PASS empty scan without an explicit result kept the pending request');
  else
    insert into handoff3_audit_results values ('GAP empty submission marked complete consumed the pending request');
  end if;

  update public.devices set request_location_next_wake = true where id = device;
  ack := public.record_device_checkin(device, token, observed, 80, scan, null, null, true);
  select * into strict saved from public.device_checkins where id = (ack->>'checkin_id')::uuid;
  if saved.wifi_aps is distinct from scan or
     (ack->'directives'->>'request_location_next_wake')::boolean is distinct from false then
    raise exception 'Authorized scan was not retained and acknowledged';
  end if;
  insert into handoff3_audit_results values ('PASS authorized completed scan was retained and acknowledged');

  begin
    perform public.record_device_checkin(device, repeat('b', 40), observed, 80, scan);
    raise exception 'Invalid device token was accepted';
  exception when sqlstate '28000' then
    insert into handoff3_audit_results values ('PASS invalid device token was rejected');
  end;
end;
$$;

select finding from handoff3_audit_results;

rollback;
