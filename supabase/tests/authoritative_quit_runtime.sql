-- Isolated owner fixture; rolled back. No hosted access.
begin;
insert into auth.users(id) values ('00000000-0000-0000-0000-0000000000b1'),('00000000-0000-0000-0000-0000000000b2'),('00000000-0000-0000-0000-0000000000b3');
insert into public.profiles(id,display_name) values ('00000000-0000-0000-0000-0000000000b1','quit-a'),('00000000-0000-0000-0000-0000000000b2','quit-b'),('00000000-0000-0000-0000-0000000000b3','quit-outsider');
insert into public.games(id,title,category,min_players,max_players,supported_modes) values ('connect_four','Connect Four','grid_strategy',2,2,array['online']);
do $test$
declare
  a uuid:='00000000-0000-0000-0000-0000000000b1';
  b uuid:='00000000-0000-0000-0000-0000000000b2';
  outsider uuid:='00000000-0000-0000-0000-0000000000b3';
  m uuid;
  start_id uuid;
  quit_id uuid;
  last_id uuid;
  ack jsonb;
  last_ack jsonb;
  board_before jsonb;
  role_name text;
  departing uuid;
  remaining uuid;
  departing_seat integer;
begin
  foreach role_name in array array['anon','authenticated','service_role'] loop
    if has_function_privilege(role_name,'private.quit_authoritative_match(uuid,uuid,integer)','EXECUTE')
       or has_table_privilege(role_name,'private.authoritative_departures','SELECT')
       or has_table_privilege(role_name,'private.authoritative_departures','INSERT') then
      raise exception 'departure privileges leaked'; end if;
  end loop;
  foreach departing in array array[a,b] loop
    remaining:=case when departing=a then b else a end;
    departing_seat:=case when departing=a then 0 else 1 end;
    start_id:=gen_random_uuid(); quit_id:=gen_random_uuid(); last_id:=gen_random_uuid();
    insert into public.matches(game_id,creator_id,status,game_mode) values ('connect_four',a,'pending','online') returning id into m;
    insert into public.match_players(match_id,seat_index,user_id,status) values (m,0,a,'active'),(m,1,b,'active');
    perform set_config('request.jwt.claim.sub','',true);
    begin perform private.quit_authoritative_match(m,quit_id,1); raise exception 'anonymous quit'; exception when sqlstate '28000' then null; end;
    perform set_config('request.jwt.claim.sub',a::text,true);
    begin perform private.quit_authoritative_match(m,quit_id,1); raise exception 'unpinned quit'; exception when sqlstate '55000' then null; end;
    perform private.start_authoritative_match(m,start_id,1);
    perform private.apply_authoritative_command(m,gen_random_uuid(),2,'{"column":3}');
    select public_state into board_before from public.matches where id=m;
    begin update public.matches set version=4 where id=m; raise exception 'unjustified version'; exception when sqlstate '55000' then null; end;
    begin update public.match_players set user_id=null,is_ai=true,ai_tier='intermediate' where match_id=m and seat_index=departing_seat;
      raise exception 'unjustified substitution'; exception when sqlstate '55000' then null; end;
    perform set_config('request.jwt.claim.sub',outsider::text,true);
    begin perform private.quit_authoritative_match(m,quit_id,3); raise exception 'outsider quit'; exception when insufficient_privilege then null; end;
    perform set_config('request.jwt.claim.sub',departing::text,true);
    begin perform private.quit_authoritative_match(m,quit_id,2); raise exception 'stale quit'; exception when serialization_failure then null; end;
    if departing=a then
      begin perform private.quit_authoritative_match(m,start_id,1); raise exception 'cross-kind quit'; exception when invalid_parameter_value then null; end;
    end if;
    ack:=private.quit_authoritative_match(m,quit_id,3);
    if ack->>'action'<>'replaced_with_intermediate_ai' or (ack->>'version')::int<>4
      or (ack->>'ai_policy_version')::int<>1 or (ack->>'seat_index')::int<>departing_seat
      or not exists(select 1 from public.matches where id=m and version=4 and status='active' and active_seat=1 and public_state=board_before and creator_id=a)
      or not exists(select 1 from public.match_players where match_id=m and seat_index=departing_seat and is_ai and user_id is null and status='active' and ai_tier='intermediate')
      or not exists(select 1 from private.authoritative_departures where match_id=m and actor_id=departing and result_version=4 and ai_policy_version=1)
    then raise exception 'invalid substitution'; end if;
    if private.quit_authoritative_match(m,quit_id,3) is distinct from ack then raise exception 'quit retry drift'; end if;
    begin perform private.quit_authoritative_match(m,quit_id,4); raise exception 'conflicting retry'; exception when invalid_parameter_value then null; end;
    begin perform private.quit_authoritative_match(m,gen_random_uuid(),4); raise exception 'second quit'; exception when insufficient_privilege then null; end;
    begin perform private.cancel_authoritative_match(m,gen_random_uuid(),4); raise exception 'departed cancellation'; exception when insufficient_privilege then null; end;
    begin perform private.apply_authoritative_command(m,gen_random_uuid(),4,'{"column":0}'); raise exception 'departed move'; exception when insufficient_privilege then null; end;
    begin perform public.accept_match_invitation(m); raise exception 'departed rejoin'; exception when insufficient_privilege then null; end;
    begin update public.match_players set user_id=departing,is_ai=false,ai_tier=null where match_id=m and seat_index=departing_seat;
      raise exception 'seat restoration'; exception when sqlstate '55000' then null; end;
    perform set_config('request.jwt.claim.sub',outsider::text,true);
    begin perform private.quit_authoritative_match(m,quit_id,3); raise exception 'outsider receipt'; exception when insufficient_privilege then null; end;
    perform set_config('request.jwt.claim.sub',remaining::text,true);
    last_ack:=private.quit_authoritative_match(m,last_id,4);
    if last_ack->>'action'<>'last_human_departed' or last_ack->'ai_policy_version' is distinct from 'null'::jsonb
      or not exists(select 1 from public.matches where id=m and version=5 and status='cancelled' and active_seat is null and public_state=board_before)
      or exists(select 1 from public.match_players where match_id=m and not is_ai)
      or (select count(*) from private.authoritative_departures where match_id=m)<>2
      or (select count(*) from private.authoritative_action_receipts where match_id=m)<>4
    then raise exception 'invalid last-human termination'; end if;
    if private.quit_authoritative_match(m,last_id,4) is distinct from last_ack then raise exception 'last quit retry drift'; end if;
    perform set_config('request.jwt.claim.sub',departing::text,true);
    if private.quit_authoritative_match(m,quit_id,3) is distinct from ack then raise exception 'historical quit retry drift'; end if;
  end loop;
  raise notice 'PASS: private substitution, both seats, creator authority, exact retries, no-human termination and lifecycle guards';
end $test$;
rollback;
