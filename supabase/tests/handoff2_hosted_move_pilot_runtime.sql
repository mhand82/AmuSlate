-- Disposable PostgreSQL only. Apply the hosted pilot DDL first.
begin;
insert into auth.users(id) values
  ('76000000-0000-0000-0000-000000000001'),
  ('76000000-0000-0000-0000-000000000002');
insert into amuslate_move_pilot.matches(id,owner_id)
values ('76100000-0000-0000-0000-000000000001', '76000000-0000-0000-0000-000000000001');
set local role authenticated;

do $$
declare
  match constant uuid := '76100000-0000-0000-0000-000000000001';
  action constant uuid := '76200000-0000-0000-0000-000000000001';
  result jsonb;
begin
  perform set_config('request.jwt.claim.sub','76000000-0000-0000-0000-000000000002',true);
  perform set_config('request.jwt.claims','{"is_anonymous":false}',true);
  begin
    perform public.amuslate_pilot_submit_move(match,action,1,'{"board":"----X----"}',1,null);
    raise exception 'Wrong account moved';
  exception when sqlstate '42501' then null; end;

  perform set_config('request.jwt.claim.sub','76000000-0000-0000-0000-000000000001',true);
  perform set_config('request.jwt.claims','{"is_anonymous":true}',true);
  begin
    perform public.amuslate_pilot_submit_move(match,action,1,'{"board":"----X----"}',1,null);
    raise exception 'Anonymous session moved';
  exception when sqlstate '42501' then null; end;

  perform set_config('request.jwt.claims','{"is_anonymous":false}',true);
  begin
    perform public.amuslate_pilot_submit_move(match,action,1,'{"board":"XX-------"}',1,null);
    raise exception 'Invalid move accepted';
  exception when sqlstate '22023' then null; end;
  result := public.amuslate_pilot_submit_move(match,action,1,'{"board":"----X----"}',1,null);
  if result->>'version' is distinct from '2' or result->>'active_seat' is distinct from '1' then
    raise exception 'Incorrect receipt';
  end if;
  if public.amuslate_pilot_submit_move(match,action,1,'{"board":"----X----"}',1,null) is distinct from result then
    raise exception 'Retry returned a different receipt';
  end if;
  begin
    perform public.amuslate_pilot_submit_move(match,action,1,'{"board":"X--------"}',1,null);
    raise exception 'Changed retry accepted';
  exception when sqlstate '22023' then null; end;
  begin
    perform public.amuslate_pilot_submit_move(match,gen_random_uuid(),1,'{"board":"X--------"}',1,null);
    raise exception 'Stale move accepted';
  exception when sqlstate '40001' then null; end;
  begin
    perform board from amuslate_move_pilot.matches where id=match;
    raise exception 'Direct test-table read was allowed';
  exception when sqlstate '42501' then null; end;
end;
$$;
reset role;
do $$
begin
  if (select board from amuslate_move_pilot.matches where id='76100000-0000-0000-0000-000000000001')
      is distinct from '----X----' then raise exception 'Wrong saved board'; end if;
  if has_function_privilege('anon','public.amuslate_pilot_submit_move(uuid,uuid,integer,jsonb,integer,jsonb)','EXECUTE')
      then raise exception 'Anonymous API access granted'; end if;
end;
$$;
rollback;
