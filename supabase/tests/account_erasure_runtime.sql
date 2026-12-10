-- Isolated runtime fixture. The managed Auth service is represented by a role
-- that can delete an Auth user and cannot modify application tables directly.
begin;

insert into public.games(id,title,category,min_players,max_players,supported_modes)
  values ('connect_four','Connect Four','grid_strategy',2,2,array['online']);

create function pg_temp.make_account(p_name text) returns uuid language plpgsql as $$
declare account uuid:=gen_random_uuid();
begin
  insert into auth.users(id) values (account);
  insert into public.profiles(id,display_name) values (account,p_name);
  return account;
end $$;

create function pg_temp.make_match(p_creator uuid,p_invitee uuid,p_action uuid,p_start boolean)
returns uuid language plpgsql as $$
declare match uuid;
begin
  perform set_config('request.jwt.claim.sub',p_creator::text,true);
  match:=(public.create_match(p_action,'connect_four','online',array[p_invitee])->>'match_id')::uuid;
  if p_start then
    perform set_config('request.jwt.claim.sub',p_invitee::text,true);
    perform public.accept_match_invitation(match);
    perform set_config('request.jwt.claim.sub',p_creator::text,true);
    perform private.start_authoritative_match(match,gen_random_uuid(),2);
  end if;
  return match;
end $$;

do $test$
declare
  creator uuid:=pg_temp.make_account('erase-active-creator');
  survivor uuid:=pg_temp.make_account('erase-survivor');
  invited uuid:=pg_temp.make_account('erase-invitee');
  quitter uuid:=pg_temp.make_account('erase-departed');
  winner uuid:=pg_temp.make_account('erase-terminal-winner');
  last_actor uuid:=pg_temp.make_account('erase-last-human');
  active_match uuid;
  pending_match uuid;
  departed_match uuid;
  terminal_match uuid;
  legacy_match uuid;
  pending_host_match uuid;
  device uuid;
  event uuid;
  action uuid:=gen_random_uuid();
  quit_action uuid:=gen_random_uuid();
  empty_board jsonb:=private.connect_four_v1_replay('[]');
  winning_board jsonb:=private.connect_four_v1_replay('[0,0,1,1,2,2,3]');
  turn_version integer:=3;
  col integer;
  role_name text;
begin
  foreach role_name in array array['anon','authenticated','service_role','amuslate_ai_worker'] loop
    if has_function_privilege(role_name,'private.erase_account_before_auth_delete()','EXECUTE')
       or has_function_privilege(role_name,'private.depart_authoritative_match(uuid,uuid,uuid,integer,text)','EXECUTE')
       or has_table_privilege(role_name,'private.account_identities','SELECT,INSERT,UPDATE,DELETE')
    then raise exception 'account erasure privilege leaked to %', role_name; end if;
  end loop;

  active_match:=pg_temp.make_match(creator,survivor,gen_random_uuid(),true);
  pending_match:=pg_temp.make_match(survivor,invited,action,false);
  pending_host_match:=pg_temp.make_match(creator,survivor,gen_random_uuid(),false);
  departed_match:=pg_temp.make_match(last_actor,quitter,gen_random_uuid(),true);
  terminal_match:=pg_temp.make_match(winner,survivor,gen_random_uuid(),true);

  foreach col in array array[0,0,1,1,2,2,3] loop
    perform set_config('request.jwt.claim.sub',case when turn_version%2=1 then winner else survivor end::text,true);
    perform private.apply_authoritative_command(terminal_match,gen_random_uuid(),turn_version,
      jsonb_build_object('column',col));
    turn_version:=turn_version+1;
  end loop;
  begin
    update public.match_players set status='account_deleted',user_id=null
      where match_id=terminal_match and seat_index=0;
    raise exception 'live terminal seat was removed';
  exception when sqlstate '55000' then null;
  end;

  insert into public.matches(game_id,creator_id,status,game_mode,public_state)
    values ('connect_four',creator,'active','online','{"legacy":true}') returning id into legacy_match;
  insert into public.match_players(match_id,seat_index,user_id,status)
    values (legacy_match,0,creator,'active'),(legacy_match,1,survivor,'active');
  insert into public.match_private_states(match_id,user_id,private_state)
    values (legacy_match,creator,'{"private":true}'),(legacy_match,survivor,'{"retained":true}');
  insert into public.match_messages(match_id,sender_id,body) values
    (active_match,creator,'remove sender content'),(active_match,survivor,'keep survivor content');

  insert into public.devices(hardware_uid,friendly_name,owner_id,credential_hash,
    claim_code_hash,location_tracking_enabled,is_lost,request_location_next_wake,
    last_location_lat,candidate_location_lat,candidate_location_count)
    values ('erase-test-console','Personal label',creator,encode(extensions.digest('test-token','sha256'),'hex'),
      'remove claim hash',true,true,true,12,13,1) returning id into device;
  insert into public.device_checkins(device_id,wifi_aps) values(device,'["test BSSID"]');
  insert into public.device_location_events(device_id,owner_id,event_type,latitude,longitude,confidence,provider,
    observed_at,dedupe_key) values (device,creator,'first_fix',12,13,0.9,'test',now(),'erasure-fixture')
    returning id into event;
  insert into public.device_alert_outbox(event_id,device_id,owner_id) values(event,device,creator);

  -- Rolling back the Auth deletion also restores the profile, pending jobs
  -- and device linkage, even after the trigger and FK cascades have run.
  begin
    delete from auth.users where id=creator;
    raise exception 'simulate interrupted erasure' using errcode='ZX001';
  exception when sqlstate 'ZX001' then null;
  end;
  if not exists(select 1 from public.profiles where id=creator)
    or not exists(select 1 from public.devices where id=device and owner_id=creator)
    or not exists(select 1 from public.matches where id=active_match and version=3)
    or exists(select 1 from private.authoritative_ai_jobs where match_id=active_match)
  then raise exception 'erasure rollback lost state'; end if;

  begin
    delete from public.profiles where id=creator;
    raise exception 'profile deletion bypassed Auth';
  exception when sqlstate '55000' then null;
  end;

  set local role amuslate_auth_admin_test;
  delete from auth.users where id=creator;
  delete from auth.users where id=invited;
  delete from auth.users where id=winner;
  reset role;

  if exists(select 1 from public.profiles where id in (creator,invited,winner))
    or exists(select 1 from auth.users where id in (creator,invited,winner))
    or (select count(*) from private.account_identities where id in (creator,invited,winner)
      and retired_at is not null)<>3
    or exists(select 1 from private.authoritative_action_receipts where actor_id in (creator,invited,winner))
    or exists(select 1 from private.match_creation_receipts where actor_id in (creator,invited,winner))
    or exists(select 1 from public.match_messages where sender_id=creator)
    or not exists(select 1 from public.match_messages where sender_id=survivor and match_id=active_match)
    or exists(select 1 from public.match_private_states where user_id=creator)
    or not exists(select 1 from public.match_private_states where user_id=survivor and match_id=legacy_match)
  then raise exception 'incorrect identity or receipt retention'; end if;

  if not exists(select 1 from public.matches where id=active_match and creator_id=creator and status='active'
      and version=4 and active_seat=0 and public_state=empty_board)
    or not exists(select 1 from public.match_players where match_id=active_match and seat_index=0
      and is_ai and ai_tier='intermediate' and user_id is null)
    or not exists(select 1 from private.authoritative_departures where match_id=active_match
      and actor_id=creator and reason='account_deleted' and action_id is null and ai_policy_version=1)
    or not exists(select 1 from private.authoritative_ai_jobs where match_id=active_match and expected_version=4)
    or not exists(select 1 from public.matches where id=legacy_match and status='cancelled'
      and public_state='{"legacy":true}' and active_seat=0)
  then raise exception 'incorrect active creator deletion lifecycle'; end if;

  if (select count(*) from public.matches where id in (pending_match,pending_host_match)
      and status='cancelled' and active_seat=0 and version=2)<>2
    or not exists(select 1 from public.match_players where match_id=pending_match and seat_index=1
      and status='account_deleted' and user_id is null and not is_ai)
    or not exists(select 1 from private.match_creation_receipts where match_id=pending_match
      and actor_id=survivor and action_id=action and not (request ? 'invitees'))
  then raise exception 'pending invitation cleanup or action reservation failed'; end if;

  if not exists(select 1 from public.matches where id=terminal_match and creator_id=winner
      and status='completed' and version=10 and public_state=winning_board and active_seat is null)
    or not exists(select 1 from public.match_players where match_id=terminal_match and seat_index=0
      and status='account_deleted' and user_id is null and not is_ai)
    or (select count(*) from private.authoritative_action_receipts where match_id=terminal_match
      and actor_id=survivor)<>3
  then raise exception 'natural result or surviving player receipts changed'; end if;

  if not exists(select 1 from public.devices where id=device and owner_id is null
      and friendly_name='Unpaired Amuslate' and not location_tracking_enabled and not is_lost
      and not request_location_next_wake and claim_code_hash is null and credential_hash is null
      and last_location_lat is null and candidate_location_lat is null and candidate_location_count=0)
    or exists(select 1 from public.device_checkins where device_id=device)
    or exists(select 1 from public.device_location_events where device_id=device)
    or exists(select 1 from public.device_alert_outbox where device_id=device)
  then raise exception 'erased account device data or consent retained'; end if;

  perform set_config('request.jwt.claim.sub',survivor::text,true);
  begin
    perform public.create_match(action,'connect_four','online',array[invited]);
    raise exception 'erased invitation action replayed';
  exception when invalid_parameter_value then null;
  end;
  perform set_config('request.jwt.claim.sub',creator::text,true);
  begin
    perform private.cancel_authoritative_match(active_match,gen_random_uuid(),4);
    raise exception 'erased creator could cancel';
  exception when insufficient_privilege then null;
  end;
  set local role authenticated;
  if exists(select 1 from public.matches where id=active_match) then
    raise exception 'erased creator could read';
  end if;
  reset role;
  begin
    insert into auth.users(id) values (creator);
    insert into public.profiles(id,display_name) values (creator,'try reusing erased account');
    raise exception 'retired identity was recreated';
  exception when insufficient_privilege then null;
  end;

  perform set_config('request.jwt.claim.sub',last_actor::text,true);
  perform private.apply_authoritative_command(departed_match,gen_random_uuid(),3,'{"column":0}');
  perform set_config('request.jwt.claim.sub',quitter::text,true);
  perform private.quit_authoritative_match(departed_match,quit_action,4);
  delete from auth.users where id=quitter;

  if not exists(select 1 from private.authoritative_departures where match_id=departed_match
      and actor_id=quitter and reason='quit' and ai_policy_version=1)
    or not exists(select 1 from private.authoritative_ai_jobs where match_id=departed_match and expected_version=5)
  then raise exception 'already departed actor lost its policy or pending job'; end if;
  begin
    perform private.quit_authoritative_match(departed_match,quit_action,4);
    raise exception 'erased account could replay a quit receipt';
  exception when insufficient_privilege then null;
  end;

  delete from auth.users where id=last_actor;
  if not exists(select 1 from public.matches where id=departed_match and status='cancelled'
      and version=6 and active_seat is null and public_state=private.connect_four_v1_replay('[0]'))
    or exists(select 1 from private.authoritative_ai_jobs where match_id=departed_match)
    or exists(select 1 from private.authoritative_ai_receipts where match_id=departed_match)
    or not exists(select 1 from private.authoritative_departures where match_id=departed_match
      and actor_id=last_actor and reason='account_deleted' and last_human)
  then raise exception 'erasing the last human failed to close the match'; end if;

  raise notice 'PASS: account erasure, rollback, pending and active roster cleanup, terminal result retention, AI policy, receipts and device data';
end $test$;
rollback;
