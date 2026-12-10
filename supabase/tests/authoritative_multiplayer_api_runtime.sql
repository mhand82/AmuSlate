-- Exercise the proposed client grants only inside this rolled-back transaction.
begin;

do $acl$
declare role_name text; signature text;
begin
  foreach role_name in array array['anon','authenticated','service_role','amuslate_ai_worker'] loop
    foreach signature in array array[
      'public.start_authoritative_match(uuid,uuid,integer)',
      'public.apply_authoritative_command(uuid,uuid,integer,jsonb)',
      'public.quit_authoritative_match(uuid,uuid,integer)',
      'public.cancel_authoritative_match(uuid,uuid,integer)',
      'public.get_authoritative_match(uuid)',
      'public.list_authoritative_matches(integer,timestamptz,uuid)'
    ] loop
      if has_function_privilege(role_name,signature,'EXECUTE') then
        raise exception 'authoritative API enabled for % on %',role_name,signature;
      end if;
    end loop;
  end loop;
end $acl$;

grant execute on function public.start_authoritative_match(uuid,uuid,integer),
  public.apply_authoritative_command(uuid,uuid,integer,jsonb),public.quit_authoritative_match(uuid,uuid,integer),
  public.cancel_authoritative_match(uuid,uuid,integer),public.get_authoritative_match(uuid),
  public.list_authoritative_matches(integer,timestamptz,uuid) to authenticated;

insert into public.games(id,title,category,min_players,max_players,supported_modes)
  values ('connect_four','Connect Four','grid_strategy',2,2,array['online']);

do $client$
declare
  a uuid:=gen_random_uuid();
  b uuid:=gen_random_uuid();
  c uuid:=gen_random_uuid();
  outside_admin uuid:=gen_random_uuid();
  m uuid;
  another uuid;
  pending uuid;
  first_page jsonb;
  next_page jsonb;
  snapshot jsonb;
  start_action uuid:=gen_random_uuid();
  move_action uuid:=gen_random_uuid();
  quit_action uuid:=gen_random_uuid();
  cancel_action uuid:=gen_random_uuid();
  ack jsonb;
begin
  insert into auth.users(id) values (a),(b),(c),(outside_admin);
  insert into public.profiles(id,display_name,role) values
    (a,'api-creator','user'),(b,'api-player','user'),(c,'api-third','user'),(outside_admin,'api-admin','admin');

  set local role authenticated;
  perform set_config('request.jwt.claim.sub','',true);
  begin
    perform public.list_authoritative_matches();
    raise exception 'missing human session accepted';
  exception when sqlstate '28000' then null;
  end;

  perform set_config('request.jwt.claim.sub',a::text,true);
  m:=(public.create_match(gen_random_uuid(),'connect_four','online',array[b])->>'match_id')::uuid;
  another:=(public.create_match(gen_random_uuid(),'connect_four','online',array[c])->>'match_id')::uuid;
  pending:=(public.create_match(gen_random_uuid(),'connect_four','online',array[b])->>'match_id')::uuid;
  if not exists(select 1 from public.matches where id=pending)
     or not exists(select 1 from public.match_players where match_id=pending and seat_index=1) then
    raise exception 'legacy lobby reads changed';
  end if;
  begin
    perform public.get_authoritative_match(pending);
    raise exception 'pending legacy match exposed in authoritative API';
  exception when insufficient_privilege then null;
  end;

  perform set_config('request.jwt.claim.sub',b::text,true);
  perform public.accept_match_invitation(m);
  begin
    perform public.start_authoritative_match(m,gen_random_uuid(),2);
    raise exception 'noncreator started match';
  exception when insufficient_privilege then null;
  end;
  perform set_config('request.jwt.claim.sub',c::text,true);
  perform public.accept_match_invitation(another);

  perform set_config('request.jwt.claim.sub',a::text,true);
  ack:=public.start_authoritative_match(m,start_action,2);
  if (ack->>'version')::integer is distinct from 3
     or public.start_authoritative_match(m,start_action,2) is distinct from ack then
    raise exception 'start acknowledgement drifted';
  end if;
  perform public.start_authoritative_match(another,gen_random_uuid(),2);
  if exists(select 1 from public.matches where id=m)
     or exists(select 1 from public.match_players where match_id=m) then
    raise exception 'raw pinned match or roster exposed';
  end if;
  snapshot:=public.get_authoritative_match(m);
  if snapshot->'can_cancel' is distinct from 'true'::jsonb
     or snapshot->'your_seat' is distinct from '0'::jsonb
     or snapshot->'version' is distinct from '3'::jsonb
     or jsonb_array_length(snapshot->'seats') is distinct from 2
     or snapshot ? 'creator_id' or snapshot->'seats'->0 ? 'user_id'
  then raise exception 'invalid match snapshot projection'; end if;
  first_page:=public.list_authoritative_matches(1);
  next_page:=public.list_authoritative_matches(1,
    (first_page->0->>'created_at')::timestamptz,(first_page->0->>'match_id')::uuid);
  if jsonb_array_length(first_page)<>1 or jsonb_array_length(next_page)<>1
     or (first_page->0->>'match_id')::uuid not in (m,another)
     or (next_page->0->>'match_id')::uuid not in (m,another)
     or first_page->0->>'match_id'=next_page->0->>'match_id'
     or public.list_authoritative_matches(1,
       (next_page->0->>'created_at')::timestamptz,(next_page->0->>'match_id')::uuid)
       is distinct from '[]'::jsonb
     or first_page->0 ? 'public_state' or first_page->0 ? 'creator_id'
  then raise exception 'pagination lost or exposed match data'; end if;
  begin
    perform public.list_authoritative_matches(51);
    raise exception 'unbounded page accepted';
  exception when invalid_parameter_value then null;
  end;

  perform set_config('request.jwt.claim.sub',outside_admin::text,true);
  if public.list_authoritative_matches() is distinct from '[]'::jsonb
     or exists(select 1 from public.matches where id=m) then
    raise exception 'administrator game membership bypass';
  end if;
  begin perform public.get_authoritative_match(m); raise exception 'outsider snapshot';
  exception when insufficient_privilege then null; end;
  begin perform public.get_authoritative_match(gen_random_uuid()); raise exception 'unknown snapshot';
  exception when insufficient_privilege then null; end;
  begin perform public.apply_authoritative_command(m,gen_random_uuid(),3,'{"column":0}'); raise exception 'outsider move';
  exception when insufficient_privilege then null; end;
  begin perform public.cancel_authoritative_match(m,gen_random_uuid(),3); raise exception 'outsider cancel';
  exception when insufficient_privilege then null; end;

  perform set_config('request.jwt.claim.sub',b::text,true);
  begin perform public.apply_authoritative_command(m,gen_random_uuid(),3,'{"column":0}'); raise exception 'wrong turn';
  exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',a::text,true);
  begin perform public.apply_authoritative_command(m,start_action,3,'{"column":0}'); raise exception 'reused start ID';
  exception when invalid_parameter_value then null; end;
  begin
    perform public.submit_move(m,gen_random_uuid(),3,'{"forged":true}',1,null);
    raise exception 'legacy client changed a pinned board';
  exception when sqlstate '55000' then null; end;
  ack:=public.apply_authoritative_command(m,move_action,3,'{"column":0}');
  if public.apply_authoritative_command(m,move_action,3,'{"column":0}') is distinct from ack then
    raise exception 'command acknowledgement drifted';
  end if;
  begin
    perform public.apply_authoritative_command(m,gen_random_uuid(),3,'{"column":0}');
    raise exception 'stale version accepted';
  exception when serialization_failure then null; end;

  perform set_config('request.jwt.claim.sub',b::text,true);
  ack:=public.quit_authoritative_match(m,quit_action,4);
  if public.quit_authoritative_match(m,quit_action,4) is distinct from ack
     or public.list_authoritative_matches() is distinct from '[]'::jsonb then
    raise exception 'quit receipt drift or reauthorization';
  end if;
  begin perform public.get_authoritative_match(m); raise exception 'departed snapshot';
  exception when insufficient_privilege then null; end;

  set local role amuslate_ai_worker;
  if not private.poll_authoritative_ai_worker() then raise exception 'AI job did not run'; end if;
  set local role authenticated;
  perform set_config('request.jwt.claim.sub',a::text,true);
  snapshot:=public.get_authoritative_match(m);
  if snapshot->'version' is distinct from '6'::jsonb
     or snapshot->'seats'->1->'is_ai' is distinct from 'true'::jsonb
     or jsonb_array_length(snapshot->'public_state'->'history') is distinct from 2
  then raise exception 'snapshot did not show the newer AI turn'; end if;
  ack:=public.cancel_authoritative_match(m,cancel_action,6);
  snapshot:=public.get_authoritative_match(m);
  if public.cancel_authoritative_match(m,cancel_action,6) is distinct from ack
     or snapshot->>'status' is distinct from 'cancelled'
     or snapshot->'active_seat' is distinct from 'null'::jsonb
     or snapshot->'can_cancel' is distinct from 'false'::jsonb
  then raise exception 'terminal snapshot or acknowledgement changed'; end if;

  ack:=public.quit_authoritative_match(another,quit_action,3);
  begin perform public.cancel_authoritative_match(another,gen_random_uuid(),4); raise exception 'former creator cancel';
  exception when insufficient_privilege then null; end;
  if public.quit_authoritative_match(another,quit_action,3) is distinct from ack then
    raise exception 'former creator lost exact quit acknowledgement';
  end if;
  set local role amuslate_auth_admin_test;
  delete from auth.users where id=a;
  set local role authenticated;
  begin perform public.quit_authoritative_match(another,quit_action,3); raise exception 'erased account replayed quit';
  exception when insufficient_privilege then null; end;
  if public.list_authoritative_matches() is distinct from '[]'::jsonb then
    raise exception 'erased account retained match listing';
  end if;
  perform set_config('request.jwt.claim.sub',c::text,true);
  snapshot:=public.get_authoritative_match(another);
  if snapshot->'version' is distinct from '4'::jsonb
     or snapshot->'can_cancel' is distinct from 'false'::jsonb
  then raise exception 'survivor lost snapshot or acquired creator authority'; end if;
  reset role;

  raise notice 'PASS: closed-by-default authoritative API, authenticated commands, RLS projections, pagination and AI/erasure integration';
end $client$;
rollback;
