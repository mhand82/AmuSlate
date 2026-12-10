-- Isolated owner-only rollback fixture; no public cancellation endpoint.
begin;
insert into auth.users(id) values ('00000000-0000-0000-0000-0000000000a1'),('00000000-0000-0000-0000-0000000000a2'),('00000000-0000-0000-0000-0000000000a3');
insert into public.profiles(id,display_name) values ('00000000-0000-0000-0000-0000000000a1','cancel-a'),('00000000-0000-0000-0000-0000000000a2','cancel-b'),('00000000-0000-0000-0000-0000000000a3','cancel-outsider');
insert into public.games(id,title,category,min_players,max_players,supported_modes) values ('connect_four','Connect Four','grid_strategy',2,2,array['online']);
do $test$
declare
  a uuid:='00000000-0000-0000-0000-0000000000a1';
  b uuid:='00000000-0000-0000-0000-0000000000a2';
  outsider uuid:='00000000-0000-0000-0000-0000000000a3';
  m uuid;
  m2 uuid;
  start_id uuid:=gen_random_uuid();
  move_id uuid:=gen_random_uuid();
  cancel_id uuid:=gen_random_uuid();
  ack jsonb;
  move_ack jsonb;
  board_before jsonb;
  roster_before jsonb;
  role_name text;
  i integer;
  cols integer[]:=array[0,0,1,1,2,2,3];
begin
  foreach role_name in array array['anon','authenticated','service_role'] loop
    if has_function_privilege(role_name,'private.cancel_authoritative_match(uuid,uuid,integer)','EXECUTE') then
      raise exception 'cancel privilege leaked'; end if;
  end loop;
  insert into public.matches(game_id,creator_id,status,game_mode) values ('connect_four',a,'pending','online') returning id into m;
  insert into public.match_players(match_id,seat_index,user_id,status) values (m,0,a,'active'),(m,1,b,'active');
  perform set_config('request.jwt.claim.sub','',true);
  begin perform private.cancel_authoritative_match(m,cancel_id,1); raise exception 'anonymous cancellation'; exception when sqlstate '28000' then null; end;
  perform set_config('request.jwt.claim.sub',a::text,true);
  begin perform private.cancel_authoritative_match(m,cancel_id,1); raise exception 'unpinned cancellation'; exception when sqlstate '55000' then null; end;
  perform private.start_authoritative_match(m,start_id,1);
  move_ack:=private.apply_authoritative_command(m,move_id,2,'{"column":3}');
  select public_state into board_before from public.matches where id=m;
  select jsonb_agg(to_jsonb(p) order by seat_index) into roster_before from public.match_players p where match_id=m;
  perform set_config('request.jwt.claim.sub',b::text,true);
  begin perform private.cancel_authoritative_match(m,cancel_id,3); raise exception 'noncreator cancelled'; exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',outsider::text,true);
  begin perform private.cancel_authoritative_match(m,cancel_id,3); raise exception 'outsider cancelled'; exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',a::text,true);
  begin perform private.cancel_authoritative_match(m,null,3); raise exception 'null action accepted'; exception when invalid_parameter_value then null; end;
  begin perform private.cancel_authoritative_match(m,cancel_id,2); raise exception 'stale cancellation'; exception when serialization_failure then null; end;
  begin perform private.cancel_authoritative_match(m,start_id,1); raise exception 'cross-kind collision'; exception when invalid_parameter_value then null; end;
  if (select count(*) from private.authoritative_action_receipts where match_id=m)<>2 then raise exception 'failed cancellation wrote receipt'; end if;
  ack:=private.cancel_authoritative_match(m,cancel_id,3);
  if ack->>'status'<>'cancelled' or (ack->>'version')::int<>4 or ack->'active_seat' is distinct from 'null'::jsonb
     or ack->>'action'<>'ended_for_everyone' then raise exception 'bad cancellation acknowledgement'; end if;
  if not exists(select 1 from public.matches where id=m and status='cancelled' and version=4 and active_seat is null and public_state=board_before)
     or (select jsonb_agg(to_jsonb(p) order by seat_index) from public.match_players p where match_id=m) is distinct from roster_before then raise exception 'cancel altered board or roster'; end if;
  if private.cancel_authoritative_match(m,cancel_id,3) is distinct from ack then raise exception 'cancel retry drift'; end if;
  if private.apply_authoritative_command(m,move_id,2,'{"column":3}') is distinct from move_ack then raise exception 'historical move retry drift'; end if;
  begin perform private.cancel_authoritative_match(m,cancel_id,4); raise exception 'cancel payload mismatch accepted'; exception when invalid_parameter_value then null; end;
  begin perform private.cancel_authoritative_match(m,gen_random_uuid(),4); raise exception 'terminal cancellation repeated'; exception when sqlstate '55000' then null; end;
  begin perform private.apply_authoritative_command(m,cancel_id,3,'{"column":3}'); raise exception 'cancel/move ID collision accepted'; exception when invalid_parameter_value then null; end;
  perform set_config('request.jwt.claim.sub',b::text,true);
  begin perform private.cancel_authoritative_match(m,cancel_id,3); raise exception 'noncreator receipt leaked'; exception when insufficient_privilege then null; end;
  begin perform private.apply_authoritative_command(m,gen_random_uuid(),4,'{"column":0}'); raise exception 'cancelled game moved'; exception when sqlstate '55000' then null; end;
  if (select count(*) from private.authoritative_action_receipts where match_id=m)<>3 then raise exception 'cancel receipt count drift'; end if;
  insert into public.matches(game_id,creator_id,status,game_mode) values ('connect_four',a,'pending','online') returning id into m2;
  insert into public.match_players(match_id,seat_index,user_id,status) values (m2,0,a,'active'),(m2,1,b,'active');
  perform set_config('request.jwt.claim.sub',a::text,true);
  perform private.start_authoritative_match(m2,gen_random_uuid(),1);
  for i in 1..7 loop
    perform set_config('request.jwt.claim.sub',case when i%2=1 then a::text else b::text end,true);
    perform private.apply_authoritative_command(m2,gen_random_uuid(),i+1,jsonb_build_object('column',cols[i]));
  end loop;
  begin perform private.cancel_authoritative_match(m2,gen_random_uuid(),9); raise exception 'completed game cancelled'; exception when sqlstate '55000' then null; end;
  if not exists(select 1 from public.matches where id=m2 and status='completed' and version=9 and public_state->>'winner_seat'='0') then raise exception 'natural win altered'; end if;
  raise notice 'PASS: private creator cancellation, authorization, receipts and terminal invariants';
end $test$;
rollback;
