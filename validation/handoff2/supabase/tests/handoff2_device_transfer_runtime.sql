begin;

insert into auth.users(id) values
 ('61000000-0000-0000-0000-000000000001'),
 ('61000000-0000-0000-0000-000000000002'),
 ('61000000-0000-0000-0000-000000000003');
insert into public.profiles(id, display_name) values
 ('61000000-0000-0000-0000-000000000001', 'transfer fixture sender'),
 ('61000000-0000-0000-0000-000000000002', 'transfer fixture recipient'),
 ('61000000-0000-0000-0000-000000000003', 'transfer fixture outsider');
insert into public.devices(id, hardware_uid, friendly_name, owner_id, credential_hash,
                           location_tracking_enabled, is_lost, request_location_next_wake, last_location_lat)
values ('62000000-0000-0000-0000-000000000001', 'transfer-fixture-hardware', 'previous private name',
        '61000000-0000-0000-0000-000000000001', encode(extensions.digest(repeat('b',64),'sha256'),'hex'),
        true, true, true, 12);
insert into public.device_location_events(device_id, owner_id, event_type, latitude, longitude,
                                          confidence, provider, observed_at, dedupe_key)
values ('62000000-0000-0000-0000-000000000001', '61000000-0000-0000-0000-000000000001',
        'first_fix', 0, 0, 1, 'fixture', now(), 'transfer-history-fixture');

set local role authenticated;
set local request.jwt.claim.sub = '61000000-0000-0000-0000-000000000003';
do $$
begin
  begin
    perform public.prepare_device_transfer('62000000-0000-0000-0000-000000000001',
      '61000000-0000-0000-0000-000000000002', repeat('a',64));
    raise exception 'outsider prepared a transfer';
  exception when sqlstate '42501' then null;
  end;
end $$;
set local request.jwt.claim.sub = '61000000-0000-0000-0000-000000000001';
do $$
declare result jsonb;
begin
  result := public.prepare_device_transfer('62000000-0000-0000-0000-000000000001',
      '61000000-0000-0000-0000-000000000002', repeat('a',64));
  if result is distinct from public.prepare_device_transfer('62000000-0000-0000-0000-000000000001',
      '61000000-0000-0000-0000-000000000002', repeat('a',64)) then
    raise exception 'preparation receipt differed on retry';
  end if;
end $$;
reset role;
do $$
begin
  begin
    perform public.device_checkin_authorize('62000000-0000-0000-0000-000000000001', repeat('b',64));
    raise exception 'old token worked during pending transfer';
  exception when sqlstate '28000' then null;
  end;
end $$;

set local role authenticated;
set local request.jwt.claim.sub = '61000000-0000-0000-0000-000000000003';
do $$
begin
  begin
    perform public.claim_device('transfer-fixture-hardware', repeat('a',64));
    raise exception 'outsider accepted a targeted code';
  exception when sqlstate '42501' then null;
  end;
end $$;
reset role;
update public.devices set transfer_expires_at = now() - interval '1 second'
where id = '62000000-0000-0000-0000-000000000001';
set local role authenticated;
set local request.jwt.claim.sub = '61000000-0000-0000-0000-000000000002';
do $$
begin
  begin
    perform public.claim_device('transfer-fixture-hardware', repeat('a',64));
    raise exception 'expired transfer code was accepted';
  exception when sqlstate '42501' then null;
  end;
end $$;

set local request.jwt.claim.sub = '61000000-0000-0000-0000-000000000001';
select public.prepare_device_transfer('62000000-0000-0000-0000-000000000001',
    '61000000-0000-0000-0000-000000000002', repeat('c',64));
select public.set_device_location_tracking('62000000-0000-0000-0000-000000000001', true);
select public.set_device_lost('62000000-0000-0000-0000-000000000001', true);
set local request.jwt.claim.sub = '61000000-0000-0000-0000-000000000002';
do $$
declare result jsonb;
begin
  result := public.claim_device('transfer-fixture-hardware', repeat('c',64));
  if coalesce(result->>'device_token', '') !~ '^[0-9a-f]{64}$'
     or result->>'device_token' = repeat('b',64) then
    raise exception 'new owner did not receive a fresh token';
  end if;
  if exists (select 1 from public.device_location_events where dedupe_key = 'transfer-history-fixture') then
    raise exception 'new owner can read previous location history';
  end if;
  if not exists (select 1 from public.devices where id = '62000000-0000-0000-0000-000000000001'
    and owner_id = auth.uid() and not location_tracking_enabled and not is_lost
    and not request_location_next_wake and friendly_name = 'AmuSlate') then
    raise exception 'new owner inherited private device settings';
  end if;
  begin
    perform public.claim_device('transfer-fixture-hardware', repeat('c',64));
    raise exception 'accepted transfer code was reusable';
  exception when sqlstate '42501' then null;
  end;
end $$;
set local request.jwt.claim.sub = '61000000-0000-0000-0000-000000000001';
do $$
begin
  if not exists (select 1 from public.device_location_events where dedupe_key = 'transfer-history-fixture')
     or exists (select 1 from public.devices where id = '62000000-0000-0000-0000-000000000001') then
    raise exception 'old owner history or new owner isolation failed';
  end if;
end $$;
reset role;
do $$
begin
  if has_schema_privilege('authenticated', 'amuslate_private', 'usage')
     or has_table_privilege('authenticated', 'amuslate_private.device_transfer_receipts', 'select') then
    raise exception 'transfer receipts exposed to authenticated clients';
  end if;
end $$;
update amuslate_private.device_transfer_receipts set expires_at = now() - interval '1 second'
where device_id = '62000000-0000-0000-0000-000000000001';
update amuslate_private.device_claim_recovery set expires_at = now() - interval '1 second'
where device_id = '62000000-0000-0000-0000-000000000001';
set local role authenticated;
set local request.jwt.claim.sub = '61000000-0000-0000-0000-000000000001';
do $$
begin
  begin
    perform public.prepare_device_transfer('62000000-0000-0000-0000-000000000001',
      '61000000-0000-0000-0000-000000000002', repeat('c',64));
    raise exception 'expired historical receipt was returned';
  exception when sqlstate '42501' then null;
  end;
end $$;
set local request.jwt.claim.sub = '61000000-0000-0000-0000-000000000002';
do $$
begin
  begin
    perform public.recover_device_claim('transfer-fixture-hardware', repeat('c',64));
    raise exception 'expired claim recovery was allowed';
  exception when sqlstate '42501' then null;
  end;
end $$;
reset role;
rollback;
