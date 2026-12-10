begin;

do $test$
declare
  player uuid:=gen_random_uuid();
  operator uuid:=gen_random_uuid();
  first_action uuid:=gen_random_uuid();
  delete_action uuid:=gen_random_uuid();
  receipt jsonb;
begin
  insert into auth.users(id) values(player),(operator);
  insert into public.profiles(id,display_name,role) values
    (player,'checkpoint-fixture-player','user'),(operator,'checkpoint-fixture-operator','admin');
  insert into public.games(id,title,category) values
    ('checkpoint_fixture','Cloud checkpoint fixture','grid_strategy');
  if has_table_privilege('authenticated','private.owner_cloud_checkpoints','select')
    or has_table_privilege('service_role','private.owner_cloud_checkpoints','select')
    or has_function_privilege('anon','public.get_my_cloud_checkpoint(text)','execute')
    or has_function_privilege('service_role','public.write_my_cloud_checkpoint(text,uuid,integer,integer,jsonb)','execute')
  then raise exception 'checkpoint privilege escaped owner RPC'; end if;

  set local role authenticated;
  perform set_config('request.jwt.claim.sub',player::text,true);
  if public.get_my_cloud_checkpoint('checkpoint_fixture')->>'revision' is distinct from '0' then
    raise exception 'empty revision mismatch';
  end if;
  begin
    perform public.write_my_cloud_checkpoint('unknown_game',first_action,0,1,'{}');
    raise exception 'unknown game accepted';
  exception when invalid_parameter_value then null; end;
  begin
    perform public.write_my_cloud_checkpoint('checkpoint_fixture',first_action,0,1,
      jsonb_build_object('data',repeat('x',16384)));
    raise exception 'oversized state accepted';
  exception when invalid_parameter_value then null; end;
  begin
    perform public.write_my_cloud_checkpoint('checkpoint_fixture',first_action,0,null,'{}');
    raise exception 'missing schema accepted';
  exception when invalid_parameter_value then null; end;

  receipt:=public.write_my_cloud_checkpoint('checkpoint_fixture',first_action,0,1,'{"turn":6,"board":[]}');
  if receipt->>'revision' is distinct from '1' or receipt ? 'state' then
    raise exception 'invalid write acknowledgement';
  end if;
  if public.write_my_cloud_checkpoint('checkpoint_fixture',first_action,0,1,'{"board":[],"turn":6}')
    is distinct from receipt then raise exception 'exact retry changed acknowledgement'; end if;
  begin
    perform public.write_my_cloud_checkpoint('checkpoint_fixture',first_action,0,1,'{"turn":8}');
    raise exception 'changed payload retry accepted';
  exception when invalid_parameter_value then null; end;

  perform set_config('request.jwt.claim.sub',operator::text,true);
  if public.get_my_cloud_checkpoint('checkpoint_fixture')->>'revision' is distinct from '0' then
    raise exception 'administrator read a different account save';
  end if;
  perform public.write_my_cloud_checkpoint('checkpoint_fixture',first_action,0,2,'{"turn":9}');
  perform set_config('request.jwt.claim.sub',player::text,true);
  if public.get_my_cloud_checkpoint('checkpoint_fixture')->'state'->>'turn' is distinct from '6' then
    raise exception 'account writes collided';
  end if;
  reset role;

  -- An inactive game remains readable and its existing private state is removable.
  update public.games set is_active=false where id='checkpoint_fixture';
  set local role authenticated;
  begin
    perform public.write_my_cloud_checkpoint('checkpoint_fixture',gen_random_uuid(),1,1,'{"turn":7}');
    raise exception 'inactive game accepted a new save';
  exception when invalid_parameter_value then null; end;
  receipt:=public.write_my_cloud_checkpoint('checkpoint_fixture',delete_action,1,null,null);
  if receipt->>'revision' is distinct from '2' or
     public.get_my_cloud_checkpoint('checkpoint_fixture')->'state' is distinct from 'null'::jsonb or
     public.write_my_cloud_checkpoint('checkpoint_fixture',delete_action,1,null,null) is distinct from receipt then
    raise exception 'delete retry or tombstone failed';
  end if;
  begin
    perform public.write_my_cloud_checkpoint('checkpoint_fixture',first_action,0,1,'{"turn":6,"board":[]}');
    raise exception 'stale save resurrected after deletion';
  exception when sqlstate 'PT409' then null; end;
  reset role;

  -- Account erasure removes the owner's save metadata and stale Auth sessions lose access.
  delete from auth.users where id=player;
  if exists(select 1 from private.owner_cloud_checkpoints where owner_id=player)
     or not exists(select 1 from private.owner_cloud_checkpoints where owner_id=operator) then
    raise exception 'checkpoint account cascade failed';
  end if;
  set local role authenticated;
  begin
    perform public.get_my_cloud_checkpoint('checkpoint_fixture');
    raise exception 'retired account accessed cloud checkpoint';
  exception when insufficient_privilege then null; end;
  reset role;
  raise notice 'PASS: isolated revisions, replay, payload bounds, private deletion and account erasure';
end $test$;
rollback;
