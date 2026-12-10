-- Isolated device and consent fixtures. No provider or hardware calls.
begin;

do $location$
declare
  account uuid:=gen_random_uuid();
  admin uuid:=gen_random_uuid();
  outsider uuid:=gen_random_uuid();
  device uuid;
  token text:='isolated-device-token-for-consent';
  observations jsonb:='[{"bssid":"02:11:22:33:44:55","rssi_dbm":-60}]';
  nearby jsonb:='["isolated-nearby-unit"]';
  estimate jsonb:='{"lat":12,"lon":13,"accuracy_m":100,"confidence":0.9,"provider":"fixture"}';
  response jsonb;
  auth_response jsonb;
  request_version bigint;
  checkin uuid;
  alert uuid;
begin
  insert into auth.users(id) values (account),(admin),(outsider);
  insert into public.profiles(id,display_name,role) values
    (account,'consent-owner','user'),(admin,'consent-admin','admin'),(outsider,'consent-outsider','user');
  insert into public.devices(hardware_uid,friendly_name,owner_id,credential_hash) values
    ('consent-test-device','Test console',account,encode(extensions.digest(token,'sha256'),'hex'))
    returning id into device;

  if has_function_privilege('anon','public.request_device_location_once(uuid)','EXECUTE')
    or has_function_privilege('authenticated','public.record_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean,bigint)','EXECUTE')
    or has_function_privilege('authenticated','public.location_alert_still_authorized(uuid)','EXECUTE')
    or has_function_privilege('service_role','private.record_authorized_device_checkin(uuid,text,timestamptz,integer,jsonb,jsonb,jsonb,boolean)','EXECUTE')
  then raise exception 'location operation privileges leaked'; end if;

  set local role authenticated;
  perform set_config('request.jwt.claim.sub',admin::text,true);
  begin perform public.set_device_location_tracking(device,true); raise exception 'admin granted owner consent';
  exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',account::text,true);
  begin perform public.request_device_location_once(device); raise exception 'location requested while opted out';
  exception when check_violation then null; end;
  begin perform public.set_device_lost(device,true); raise exception 'lost status overrode consent';
  exception when check_violation then null; end;
  set local role service_role;
  response:=public.record_device_checkin(device,token,now(),75,observations,nearby,estimate,true,1);
  checkin:=(response->>'checkin_id')::uuid;
  reset role;
  if not exists(select 1 from public.device_checkins where id=checkin and battery_pct=75
      and wifi_aps='[]' and nearby_units is null and resolved_location is null)
    or exists(select 1 from public.device_location_events where device_id=device)
  then raise exception 'no-consent heartbeat stored location inputs'; end if;

  set local role authenticated;
  perform public.set_device_location_tracking(device,true);
  response:=public.request_device_location_once(device);
  request_version:=(response->>'location_request_version')::bigint;
  if response->'is_lost' is distinct from 'false'::jsonb
     or public.request_device_location_once(device) is distinct from response then
    raise exception 'one-shot request changed lost status or was not idempotent';
  end if;

  set local role service_role;
  auth_response:=public.device_checkin_authorize(device,token);
  if (auth_response->>'location_request_version')::bigint is distinct from request_version then
    raise exception 'scan authorization and request generation disagree';
  end if;
  response:=public.record_device_checkin(device,token,now(),75,'[]',null,null,false,null);
  if response->'directives'->'request_location_next_wake' is distinct from 'true'::jsonb then
    raise exception 'heartbeat consumed one-shot request';
  end if;
  response:=public.record_device_checkin(device,token,now(),75,observations,nearby,estimate,true,request_version-1);
  checkin:=(response->>'checkin_id')::uuid;
  reset role;
  if not exists(select 1 from public.device_checkins where id=checkin and wifi_aps='[]'
      and nearby_units is null and resolved_location is null)
    or response->'directives'->'request_location_next_wake' is distinct from 'true'::jsonb
  then raise exception 'stale scan retained data or cleared request'; end if;

  set local role service_role;
  response:=public.record_device_checkin(device,token,now(),75,observations,nearby,estimate,true,request_version);
  checkin:=(response->>'checkin_id')::uuid;
  if response->'directives'->'request_location_next_wake' is distinct from 'false'::jsonb
    or (response->'directives'->>'location_request_version')::bigint is distinct from request_version+1 then
    raise exception 'successful one-shot scan did not consume its generation';
  end if;
  select outbox_id into alert from public.claim_pending_location_alerts(1);
  if alert is null or not public.location_alert_still_authorized(alert) then
    raise exception 'authorized location alert was not issued';
  end if;
  reset role;
  if not exists(select 1 from public.device_checkins where id=checkin and wifi_aps=observations
      and nearby_units=nearby and resolved_location=estimate)
    or (select count(*) from public.device_location_events where device_id=device)<>1
    or (select count(*) from public.device_audit_events where device_id=device and action='location_requested')<>1
  then raise exception 'accepted one-shot scan or audit missing'; end if;

  set local role authenticated;
  response:=public.request_device_location_once(device);
  request_version:=(response->>'location_request_version')::bigint;
  perform public.set_device_lost(device,false);
  set local role service_role;
  if public.location_alert_still_authorized(alert) or exists(select 1 from public.claim_pending_location_alerts(1)) then
    raise exception 'mark found left a location delivery pending';
  end if;
  response:=public.record_device_checkin(device,token,now(),75,observations,nearby,estimate,true,request_version);
  checkin:=(response->>'checkin_id')::uuid;
  reset role;
  if not exists(select 1 from public.device_checkins where id=checkin and wifi_aps='[]'
      and nearby_units is null and resolved_location is null)
    or not exists(select 1 from public.device_audit_events where device_id=device and action='location_request_cancelled')
  then raise exception 'mark found retained stale scan or missed cancellation audit'; end if;

  set local role authenticated;
  perform set_config('request.jwt.claim.sub',outsider::text,true);
  begin perform public.request_device_location_once(device); raise exception 'outsider could request location';
  exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',account::text,true);
  perform public.set_device_lost(device,true);
  set local role service_role;
  auth_response:=public.device_checkin_authorize(device,token);
  request_version:=(auth_response->>'location_request_version')::bigint;
  set local role authenticated;
  perform public.set_device_location_tracking(device,false);
  perform public.set_device_location_tracking(device,true);

  set local role service_role;
  response:=public.record_device_checkin(device,token,now(),75,observations,nearby,estimate,true,request_version);
  checkin:=(response->>'checkin_id')::uuid;
  reset role;
  if not exists(select 1 from public.device_checkins where id=checkin and wifi_aps='[]'
      and nearby_units is null and resolved_location is null)
  then raise exception 'older consent generation became valid after reopt-in'; end if;

  raise notice 'PASS: owner consent, one-shot request, generation revalidation, location minimization and alert cancellation';
end $location$;
rollback;
