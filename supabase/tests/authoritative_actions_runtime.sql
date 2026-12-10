-- Owner-only rollback fixture; auth.uid() is simulated by isolated CI.
begin;
insert into auth.users(id) values ('00000000-0000-0000-0000-000000000091'),('00000000-0000-0000-0000-000000000092'),('00000000-0000-0000-0000-000000000093');
insert into public.profiles(id,display_name) values ('00000000-0000-0000-0000-000000000091','cmd-a'),('00000000-0000-0000-0000-000000000092','cmd-b'),('00000000-0000-0000-0000-000000000093','cmd-outsider');
insert into public.games(id,title,category,min_players,max_players,supported_modes) values ('connect_four','Connect Four','grid_strategy',2,2,array['online']);
do $test$
declare
  a uuid:='00000000-0000-0000-0000-000000000091';
  b uuid:='00000000-0000-0000-0000-000000000092';
  outsider uuid:='00000000-0000-0000-0000-000000000093';
  m uuid;
  start_id uuid:=gen_random_uuid();
  move_id uuid;
  start_ack jsonb;
  move_ack jsonb;
  first_id uuid;
  first_ack jsonb;
  last_id uuid;
  last_ack jsonb;
  i integer;
  cols integer[]:=array[0,0,1,1,2,2,3];
  role_name text;
begin
  foreach role_name in array array['anon','authenticated','service_role'] loop
    if has_function_privilege(role_name,'private.start_authoritative_match(uuid,uuid,integer)','EXECUTE')
      or has_function_privilege(role_name,'private.apply_authoritative_command(uuid,uuid,integer,jsonb)','EXECUTE')
      or has_table_privilege(role_name,'private.authoritative_action_receipts','SELECT')
      or has_table_privilege(role_name,'private.authoritative_action_receipts','INSERT') then
      raise exception 'private transaction privilege leaked'; end if;
  end loop;
  insert into public.matches(game_id,creator_id,status,game_mode) values ('connect_four',a,'pending','online') returning id into m;
  insert into public.match_players(match_id,seat_index,user_id,status) values (m,0,a,'active'),(m,1,b,'invited');
  perform set_config('request.jwt.claim.sub',b::text,true);
  begin perform private.start_authoritative_match(m,start_id,1); raise exception 'noncreator started'; exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',a::text,true);
  begin perform private.start_authoritative_match(m,start_id,1); raise exception 'unready start'; exception when sqlstate '55000' then null; end;
  if exists(select 1 from private.authoritative_action_receipts where match_id=m) then raise exception 'failed start receipt'; end if;
  update public.match_players set status='active' where match_id=m and seat_index=1;
  begin perform private.start_authoritative_match(m,start_id,2); raise exception 'stale start'; exception when serialization_failure then null; end;
  start_ack:=private.start_authoritative_match(m,start_id,1);
  if (start_ack->>'version')::int<>2 or start_ack->>'status'<>'active' then raise exception 'bad start ack'; end if;
  if private.start_authoritative_match(m,start_id,1) is distinct from start_ack then raise exception 'start retry drift'; end if;
  begin perform private.start_authoritative_match(m,start_id,2); raise exception 'start payload collision'; exception when invalid_parameter_value then null; end;
  begin perform private.apply_authoritative_command(m,start_id,2,'{"column":0}'); raise exception 'cross kind collision'; exception when invalid_parameter_value then null; end;
  perform set_config('request.jwt.claim.sub',b::text,true);
  begin perform private.apply_authoritative_command(m,gen_random_uuid(),2,'{"column":0}'); raise exception 'wrong turn'; exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',a::text,true);
  begin perform private.apply_authoritative_command(m,gen_random_uuid(),1,'{"column":0}'); raise exception 'stale move'; exception when serialization_failure then null; end;
  begin perform private.apply_authoritative_command(m,gen_random_uuid(),2,'{"column":0,"winner":0}'); raise exception 'forged move'; exception when invalid_parameter_value then null; end;
  for i in 1..7 loop
    perform set_config('request.jwt.claim.sub',case when i%2=1 then a::text else b::text end,true);
    move_id:=gen_random_uuid();
    move_ack:=private.apply_authoritative_command(m,move_id,i+1,jsonb_build_object('column',cols[i]));
    if (move_ack->>'version')::int<>i+2 then raise exception 'bad move version'; end if;
    if i=1 then first_id:=move_id; first_ack:=move_ack; end if;
    if i=7 then last_id:=move_id; last_ack:=move_ack; end if;
  end loop;
  if not exists(select 1 from public.matches where id=m and version=9 and status='completed' and active_seat is null and public_state->>'winner_seat'='0') then raise exception 'bad terminal state'; end if;
  if private.apply_authoritative_command(m,last_id,8,'{"column":3}') is distinct from last_ack then raise exception 'terminal retry drift'; end if;
  if private.apply_authoritative_command(m,first_id,2,'{"column":0}') is distinct from first_ack then raise exception 'old retry drift'; end if;
  if private.start_authoritative_match(m,start_id,1) is distinct from start_ack then raise exception 'old start retry drift'; end if;
  begin perform private.apply_authoritative_command(m,first_id,2,'{"column":1}'); raise exception 'move payload collision'; exception when invalid_parameter_value then null; end;
  begin perform private.apply_authoritative_command(m,gen_random_uuid(),9,'{"column":4}'); raise exception 'terminal move accepted'; exception when sqlstate '55000' then null; end;
  perform set_config('request.jwt.claim.sub',outsider::text,true);
  begin perform private.apply_authoritative_command(m,first_id,2,'{"column":0}'); raise exception 'outsider retry'; exception when insufficient_privilege then null; end;
  begin perform private.start_authoritative_match(m,start_id,1); raise exception 'outsider start retry'; exception when insufficient_privilege then null; end;
  if (select count(*) from private.authoritative_action_receipts where match_id=m)<>8
    or (select version from public.matches where id=m)<>9 then raise exception 'receipt count or version drift'; end if;
  raise notice 'PASS: private start and command transactions, receipts, terminal and authorization';
end $test$;
rollback;
