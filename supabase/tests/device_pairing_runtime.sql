-- Isolated database fixture. All pairing and device records roll back.
begin;

do $pairing$
declare
  operator_id uuid:=gen_random_uuid();
  old_owner uuid:=gen_random_uuid();
  next_owner uuid:=gen_random_uuid();
  outsider uuid:=gen_random_uuid();
  legacy_device uuid;
  fixture_device uuid;
  old_inventory uuid;
  attempt_id uuid:=gen_random_uuid();
  next_attempt_id uuid:=gen_random_uuid();
  uid text:='esp32-pairing-fixture';
  provision jsonb;
  old_key text;
  setup_key text;
  receipt jsonb;
  old_receipt jsonb;
  code text:='014acc6b39dda20e';
  code_hash text:=encode(extensions.digest(code,'sha256'),'hex');
  poll_proof text:=repeat('a1',32);
  poll_hash text:=encode(extensions.digest(poll_proof,'sha256'),'hex');
  checkin_token text:=repeat('b2',32);
  checkin_hash text:=encode(extensions.digest(checkin_token,'sha256'),'hex');
  generation bigint;
  role_name text;
begin
  insert into auth.users(id) values(operator_id),(old_owner),(next_owner),(outsider);
  insert into public.profiles(id,display_name,role) values
    (operator_id,'pairing-operator','admin'),(old_owner,'pairing-owner','user'),
    (next_owner,'pairing-next-owner','user'),(outsider,'unscoped-pairing-admin','admin');
  perform private.set_admin_permission(operator_id,'devices.provision',true);
  insert into public.devices(hardware_uid,friendly_name,owner_id,credential_hash)
    values('legacy-paired-fixture','Legacy',old_owner,checkin_hash) returning id into legacy_device;
  insert into public.devices(hardware_uid,friendly_name,credential_hash,location_tracking_enabled,is_lost,
    request_location_next_wake,last_resolved_zone,last_location_lat) values
    (uid,'Previous owner label',checkin_hash,true,true,true,'stale location',12) returning id into old_inventory;
  insert into public.device_checkins(device_id,wifi_aps) values (old_inventory,'["old observation"]');

  foreach role_name in array array['anon','authenticated','service_role','amuslate_ai_worker'] loop
    if has_table_privilege(role_name,'private.device_pairing_enrollments','SELECT,INSERT,UPDATE,DELETE')
       or has_table_privilege(role_name,'private.device_pairing_attempts','SELECT,INSERT,UPDATE,DELETE')
       or has_function_privilege(role_name,'public.claim_device(text,text,text)','EXECUTE')
    then raise exception 'pairing table or retired claim path leaked to %',role_name; end if;
  end loop;
  if has_function_privilege('authenticated','public.begin_device_pairing(text,text,uuid,text,text,text)','EXECUTE')
     or has_function_privilege('authenticated','public.poll_device_pairing(uuid,text)','EXECUTE')
     or has_function_privilege('anon','public.confirm_device_pairing(text,text,text)','EXECUTE')
     or has_function_privilege('service_role','public.confirm_device_pairing(text,text,text)','EXECUTE')
  then raise exception 'device and human pairing operations blurred'; end if;

  set local role authenticated;
  perform set_config('request.jwt.claim.sub',outsider::text,true);
  begin perform public.admin_provision_device(uid,'Inventory'); raise exception 'unscoped admin provisioned';
  exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',operator_id::text,true);
  old_key:=public.admin_provision_device(uid,'Inventory')->>'setup_key';
  provision:=public.admin_provision_device(uid,'Inventory');
  fixture_device:=(provision->>'device_id')::uuid;
  setup_key:=provision->>'setup_key';
  if setup_key=old_key or char_length(setup_key)<>64 or fixture_device<>old_inventory then
    raise exception 'setup key did not rotate or inventory identity changed';
  end if;
  reset role;
  if not exists(select 1 from public.devices where id=fixture_device and credential_hash is null
    and not location_tracking_enabled and not is_lost and not request_location_next_wake
    and last_resolved_zone is null and last_location_lat is null)
    or exists(select 1 from public.device_checkins where device_id=fixture_device)
  then raise exception 'provisioning stale inventory retained operational data'; end if;

  set local role service_role;
  begin
    perform public.begin_device_pairing(uid,old_key,attempt_id,code_hash,poll_hash,checkin_hash);
    raise exception 'retired setup key began pairing';
  exception when insufficient_privilege then null; end;
  receipt:=public.begin_device_pairing(uid,setup_key,attempt_id,code_hash,poll_hash,checkin_hash);
  if receipt->>'state' is distinct from 'pending'
     or public.begin_device_pairing(uid,setup_key,attempt_id,code_hash,poll_hash,checkin_hash) is distinct from receipt
     or public.poll_device_pairing(attempt_id,poll_proof) is distinct from receipt
  then raise exception 'pending pairing was not retryable'; end if;
  begin
    perform public.begin_device_pairing(uid,setup_key,attempt_id,repeat('1',64),poll_hash,checkin_hash);
    raise exception 'different payload reused attempt';
  exception when invalid_parameter_value then null; end;
  begin
    perform public.begin_device_pairing(uid,setup_key,next_attempt_id,code_hash,poll_hash,checkin_hash);
    raise exception 'another attempt replaced a live display code';
  exception when sqlstate '55000' then null; end;
  begin perform public.poll_device_pairing(attempt_id,checkin_token); raise exception 'check-in credential polled pairing';
  exception when insufficient_privilege then null; end;
  begin perform public.device_checkin_authorize(fixture_device,checkin_token); raise exception 'unpaired check-in credential accepted';
  exception when sqlstate '28000' then null; end;
  if public.device_checkin_authorize(legacy_device,checkin_token)->>'owner_id' is distinct from old_owner::text then
    raise exception 'existing check-in credential stopped working';
  end if;
  reset role;

  if not exists(select 1 from private.device_pairing_enrollments where device_id=fixture_device
      and setup_key_hash=encode(extensions.digest(setup_key,'sha256'),'hex'))
    or not exists(select 1 from private.device_pairing_attempts where device_id=fixture_device
      and display_code_hash=code_hash and poll_secret_hash=poll_hash and checkin_token_hash=checkin_hash)
    or exists(select 1 from public.device_audit_events where device_id=fixture_device
      and (metadata::text like '%'||setup_key||'%' or metadata::text like '%'||checkin_hash||'%'))
  then raise exception 'pairing secret handling or audit failed'; end if;

  update private.device_pairing_attempts set expires_at=now()-interval '1 second' where device_id=fixture_device;
  set local role service_role;
  if public.poll_device_pairing(attempt_id,poll_proof)->>'state' is distinct from 'expired' then
    raise exception 'expired attempt still appeared pending';
  end if;
  set local role authenticated;
  perform set_config('request.jwt.claim.sub',old_owner::text,true);
  begin perform public.confirm_device_pairing(uid,code); raise exception 'expired display code was accepted';
  exception when insufficient_privilege then null; end;
  reset role;
  -- Use a fresh display code and secrets after the first attempt expires.
  code:='42b1a98c6b2130da';
  code_hash:=encode(extensions.digest(code,'sha256'),'hex');
  set local role service_role;
  receipt:=public.begin_device_pairing(uid,setup_key,next_attempt_id,code_hash,poll_hash,checkin_hash);
  if receipt->>'state' is distinct from 'pending' then raise exception 'fresh device attempt rejected'; end if;

  set local role authenticated;
  begin perform public.confirm_device_pairing(uid,'ffff-ffff-ffff-ffff'); raise exception 'wrong display code accepted';
  exception when insufficient_privilege then null; end;
  old_receipt:=public.confirm_device_pairing(uid,'42B1-A98C-6B21-30DA','Owner name');
  receipt:=public.list_my_paired_devices();
  if jsonb_array_length(receipt)<>2 or receipt::text like '%credential_hash%'
    or not (receipt @> jsonb_build_array(jsonb_build_object('device_id',fixture_device,'friendly_name','Owner name')))
  then raise exception 'owner device listing is stale or exposes secret data'; end if;
  if old_receipt->>'state' is distinct from 'paired'
     or old_receipt ? 'checkin_token' or old_receipt ? 'owner_id'
     or public.confirm_device_pairing(uid,code,'Changed name') is distinct from old_receipt
  then raise exception 'confirmation replay changed or exposed valid pairing'; end if;
  perform set_config('request.jwt.claim.sub',next_owner::text,true);
  if public.list_my_paired_devices() is distinct from '[]'::jsonb then
    raise exception 'nonowner saw paired inventory';
  end if;
  begin perform public.confirm_device_pairing(uid,code); raise exception 'other account replayed paired receipt';
  exception when insufficient_privilege then null; end;
  begin perform public.revoke_device_pairing(fixture_device); raise exception 'other account revoked';
  exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',operator_id::text,true);
  begin perform public.admin_provision_device(uid,'Another owner'); raise exception 'provisioner took over owned device';
  exception when sqlstate '55000' then null; end;

  set local role service_role;
  if public.poll_device_pairing(next_attempt_id,poll_proof) is distinct from old_receipt
     or public.device_checkin_authorize(fixture_device,checkin_token)->>'owner_id' is distinct from old_owner::text
  then raise exception 'console could not recover completed pairing'; end if;
  reset role;
  if exists(select 1 from private.device_pairing_enrollments where device_id=fixture_device)
     or not exists(select 1 from public.devices where id=fixture_device and friendly_name='Owner name'
       and not location_tracking_enabled and not is_lost and not request_location_next_wake)
  then raise exception 'approval did not consume setup or implicitly enabled location'; end if;

  set local role authenticated;
  perform set_config('request.jwt.claim.sub',old_owner::text,true);
  perform public.set_device_location_tracking(fixture_device,true);
  receipt:=public.request_device_location_once(fixture_device);
  generation:=(receipt->>'location_request_version')::bigint;
  set local role service_role;
  perform public.record_device_checkin(fixture_device,checkin_token,now(),85,'[]',null,
    '{"lat":12,"lon":13,"accuracy_m":90,"confidence":0.9,"provider":"fixture"}',true,generation);
  set local role authenticated;
  if not public.revoke_device_pairing(fixture_device) then raise exception 'owner could not revoke'; end if;
  set local role service_role;
  begin perform public.poll_device_pairing(next_attempt_id,poll_proof); raise exception 'revoked poll proof replayed';
  exception when insufficient_privilege then null; end;
  begin perform public.device_checkin_authorize(fixture_device,checkin_token); raise exception 'revoked token authorized';
  exception when sqlstate '28000' then null; end;
  reset role;
  if not exists(select 1 from public.devices where id=fixture_device and owner_id is null
       and credential_hash is null and not location_tracking_enabled and last_resolved_zone is null)
     or exists(select 1 from public.device_alert_outbox where device_id=fixture_device)
     or exists(select 1 from public.device_checkins where device_id=fixture_device)
     or exists(select 1 from private.device_pairing_attempts where device_id=fixture_device)
     or not exists(select 1 from public.device_audit_events where device_id=fixture_device
       and owner_id=old_owner and actor_id=old_owner and action='unpaired')
  then raise exception 'device revocation cleanup or audit failed'; end if;

  set local role authenticated;
  perform set_config('request.jwt.claim.sub',operator_id::text,true);
  setup_key:=public.admin_provision_device(uid,'Reissued inventory')->>'setup_key';
  reset role;
  attempt_id:=gen_random_uuid();
  checkin_token:=repeat('c3',32);
  checkin_hash:=encode(extensions.digest(checkin_token,'sha256'),'hex');
  set local role service_role;
  perform public.begin_device_pairing(uid,setup_key,attempt_id,code_hash,poll_hash,checkin_hash);
  set local role authenticated;
  perform set_config('request.jwt.claim.sub',next_owner::text,true);
  perform public.confirm_device_pairing(uid,code);
  if exists(select 1 from public.device_location_events where device_id=fixture_device)
     or not exists(select 1 from public.devices where id=fixture_device and owner_id=next_owner
       and not location_tracking_enabled) then raise exception 're-pair restored prior owner location'; end if;

  set local role amuslate_auth_admin_test;
  delete from auth.users where id=next_owner;
  reset role;
  if exists(select 1 from private.device_pairing_attempts where device_id=fixture_device)
    or not exists(select 1 from public.devices where id=fixture_device and owner_id is null and credential_hash is null)
  then raise exception 'account erasure left pairing state'; end if;

  raise notice 'PASS: scoped provisioning, device proof, owner confirmation, expiry, retry, revocation and erasure';
end $pairing$;
rollback;
