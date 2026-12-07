-- Disposable database fixture. Rolls back all records.
begin;

insert into auth.users(id) values
 ('51000000-0000-0000-0000-000000000001'),
 ('51000000-0000-0000-0000-000000000002');
insert into public.profiles(id, display_name) values
 ('51000000-0000-0000-0000-000000000001', 'device fixture owner'),
 ('51000000-0000-0000-0000-000000000002', 'device fixture outsider');
insert into public.devices(id, hardware_uid, friendly_name, claim_code_hash)
values (
 '52000000-0000-0000-0000-000000000001',
 'fixture-device-hardware',
 'fixture console',
 encode(extensions.digest('fixture-code-one', 'sha256'), 'hex')
);

set local role authenticated;
set local request.jwt.claim.sub = '51000000-0000-0000-0000-000000000001';
do $$
declare
  device_id constant uuid := '52000000-0000-0000-0000-000000000001';
  claim jsonb;
begin
  claim := public.claim_device('fixture-device-hardware', 'fixture-code-one');
  if claim->>'device_id' is distinct from device_id::text
     or coalesce(claim->>'device_token', '') !~ '^[0-9a-f]{64}$' then
    raise exception 'device claim returned invalid credentials';
  end if;
  perform set_config('amuslate.fixture.device_token', claim->>'device_token', true);
  begin
    perform public.claim_device('fixture-device-hardware', 'fixture-code-one');
    raise exception 'one-time code was reusable';
  exception when sqlstate '42501' then null;
  end;
  perform public.set_device_location_tracking(device_id, true);
  perform public.set_device_lost(device_id, true);
  perform public.set_device_location_tracking(device_id, false);
end $$;

set local request.jwt.claim.sub = '51000000-0000-0000-0000-000000000002';
do $$
begin
  begin
    perform public.set_device_location_tracking('52000000-0000-0000-0000-000000000001', true);
    raise exception 'a nonowner changed location consent';
  exception when sqlstate '42501' then null;
  end;
end $$;

reset role;
do $$
declare
  device_id constant uuid := '52000000-0000-0000-0000-000000000001';
  token text := current_setting('amuslate.fixture.device_token');
  directives jsonb;
begin
  if not exists (
    select 1 from public.devices d
    where d.id = device_id and d.claim_code_hash is null
      and d.credential_hash = encode(extensions.digest(token, 'sha256'), 'hex')
  ) then
    raise exception 'device token is not stored as its expected hash';
  end if;
  directives := public.device_checkin_authorize(device_id, token);
  if directives->'is_lost' is distinct from 'true'::jsonb
     or directives->'location_tracking_enabled' is distinct from 'false'::jsonb
     or directives->'request_location_next_wake' is distinct from 'false'::jsonb then
    raise exception 'opt-out did not suppress a pending lost-mode scan';
  end if;
  if has_function_privilege('authenticated', 'public.device_checkin_authorize(uuid,text)', 'EXECUTE')
     or has_function_privilege('anon', 'public.claim_device(text,text,text)', 'EXECUTE') then
    raise exception 'device credential or claim boundary has incorrect grants';
  end if;
end $$;

insert into public.device_location_events(
  id, device_id, owner_id, event_type, latitude, longitude, confidence, provider, observed_at, dedupe_key
) values ('53000000-0000-0000-0000-000000000001', '52000000-0000-0000-0000-000000000001',
          '51000000-0000-0000-0000-000000000001', 'first_fix', 0, 0, 1, 'fixture', now(), 'fixture-revoke');
insert into public.device_alert_outbox(event_id, device_id, owner_id)
values ('53000000-0000-0000-0000-000000000001', '52000000-0000-0000-0000-000000000001',
        '51000000-0000-0000-0000-000000000001');

set local role authenticated;
do $$
begin
  begin
    perform public.revoke_device_credential('52000000-0000-0000-0000-000000000001');
    raise exception 'a nonowner revoked the credential';
  exception when sqlstate '42501' then null;
  end;
end $$;
set local request.jwt.claim.sub = '51000000-0000-0000-0000-000000000001';
do $$
declare
  device_id constant uuid := '52000000-0000-0000-0000-000000000001';
begin
  if public.revoke_device_credential(device_id) is distinct from
     jsonb_build_object('device_id', device_id, 'revoked', true) then
    raise exception 'revocation receipt mismatch';
  end if;
  perform public.revoke_device_credential(device_id);
end $$;
reset role;

do $$
declare id_value constant uuid := '52000000-0000-0000-0000-000000000001';
begin
  begin
    perform public.device_checkin_authorize(id_value, current_setting('amuslate.fixture.device_token'));
    raise exception 'revoked device token was accepted';
  exception when sqlstate '28000' then null;
  end;
  if not exists (select 1 from public.devices where id = id_value
      and owner_id = '51000000-0000-0000-0000-000000000001'
      and not location_tracking_enabled and not is_lost and not request_location_next_wake) then
    raise exception 'revocation failed to preserve ownership or clear recovery directives';
  end if;
  if not exists (select 1 from public.device_alert_outbox where device_id = id_value
                  and status = 'failed' and last_error = 'device_credential_revoked') then
    raise exception 'revocation left a queued alert eligible for dispatch';
  end if;
  if (select count(*) from public.device_audit_events where device_id = id_value
      and action = 'credential_revoked') <> 1 then
    raise exception 'revocation is not audit-idempotent';
  end if;
  if has_function_privilege('anon', 'public.revoke_device_credential(uuid)', 'EXECUTE') then
    raise exception 'anonymous revocation privilege';
  end if;
end $$;

rollback;

