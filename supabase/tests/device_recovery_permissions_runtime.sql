-- Recovery functions require separate scope. Isolated data rolls back.
begin;

do $test$
declare
  account uuid:=gen_random_uuid();
  legacy_admin uuid:=gen_random_uuid();
  provisioner uuid:=gen_random_uuid();
  recovery_admin uuid:=gen_random_uuid();
  owned uuid;
  inventory uuid;
  summary jsonb;
begin
  insert into auth.users(id) values(account),(legacy_admin),(provisioner),(recovery_admin);
  insert into public.profiles(id,display_name,role) values
    (account,'scoped-device-owner','user'),(legacy_admin,'legacy-device-admin','admin'),
    (provisioner,'scoped-device-provisioner','admin'),(recovery_admin,'scoped-device-responder','admin');
  perform private.set_admin_permission(provisioner,'devices.provision',true);
  perform private.set_admin_permission(recovery_admin,'devices.recover',true);
  insert into public.devices(hardware_uid,friendly_name,owner_id)
    values('scoped-device-1','Owner private console',account) returning id into owned;
  insert into public.devices(hardware_uid,friendly_name)
    values('scoped-device-2','Unassigned inventory') returning id into inventory;
  insert into public.device_location_events(device_id,owner_id,event_type,latitude,longitude,confidence,provider,
    observed_at,dedupe_key) values (owned,account,'first_fix',12,13,0.95,'fixture',now(),'scoped-recovery-fixture');

  set local role authenticated;
  perform set_config('request.jwt.claim.sub',legacy_admin::text,true);
  if exists(select 1 from public.devices where id in (owned,inventory))
    or exists(select 1 from public.device_location_events where device_id=owned) then
    raise exception 'unscoped admin saw private device rows';
  end if;
  begin perform public.set_device_lost(owned,false); raise exception 'legacy admin changed lost state';
  exception when insufficient_privilege then null; end;

  perform set_config('request.jwt.claim.sub',provisioner::text,true);
  summary:=public.admin_list_unpaired_devices();
  if not (summary @> jsonb_build_array(jsonb_build_object('device_id',inventory)))
     or summary @> jsonb_build_array(jsonb_build_object('device_id',owned))
     or summary::text like '%location%' then raise exception 'inventory exposed owned hardware or location'; end if;
  begin perform public.request_device_location_once(owned); raise exception 'provision scope authorized recovery';
  exception when insufficient_privilege then null; end;

  perform set_config('request.jwt.claim.sub',recovery_admin::text,true);
  begin perform public.set_device_location_tracking(owned,true); raise exception 'recovery granted consent';
  exception when insufficient_privilege then null; end;
  begin perform public.request_device_location_once(owned); raise exception 'recovery overrode opt-out';
  exception when check_violation then null; end;
  begin perform public.revoke_device_pairing(owned); raise exception 'recovery revoked ownership';
  exception when insufficient_privilege then null; end;
  begin perform public.admin_list_unpaired_devices(); raise exception 'recovery saw provisioner inventory';
  exception when insufficient_privilege then null; end;

  perform set_config('request.jwt.claim.sub',account::text,true);
  perform public.set_device_location_tracking(owned,true);
  if not exists(select 1 from public.device_location_events where device_id=owned) then
    raise exception 'owner lost location access'; end if;
  perform set_config('request.jwt.claim.sub',recovery_admin::text,true);
  summary:=public.request_device_location_once(owned);
  if summary->'request_location_next_wake' is distinct from 'true'::jsonb
     or exists(select 1 from public.device_location_events where device_id=owned)
     or exists(select 1 from public.device_audit_events where device_id=owned)
  then raise exception 'scoped recovery leaked owner data or failed to request scan'; end if;
  perform public.set_device_location_tracking(owned,false);
  reset role;

  if not exists(select 1 from public.device_audit_events where device_id=owned and actor_id=recovery_admin
      and owner_id=account and action='location_requested')
     or not exists(select 1 from public.device_audit_events where device_id=owned and actor_id=recovery_admin
      and owner_id=account and action='tracking_disabled')
     or not exists(select 1 from public.devices where id=owned and not location_tracking_enabled
       and not request_location_next_wake)
  then raise exception 'scoped recovery or owner audit failed'; end if;

  perform private.set_admin_permission(recovery_admin,'devices.recover',false);
  set local role authenticated;
  begin perform public.set_device_lost(owned,false); raise exception 'revoked recovery scope worked';
  exception when insufficient_privilege then null; end;
  reset role;
  raise notice 'PASS: separated provision and recovery scopes, owner-only location, consent and audit';
end $test$;
rollback;
