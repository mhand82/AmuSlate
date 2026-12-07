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

rollback;

