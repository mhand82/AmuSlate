-- Isolated owner fixtures; no client activation, command or cancellation endpoint.
begin;
insert into auth.users(id) values ('00000000-0000-0000-0000-000000000081'),('00000000-0000-0000-0000-000000000082');
insert into public.profiles(id,display_name) values ('00000000-0000-0000-0000-000000000081','life-a'),('00000000-0000-0000-0000-000000000082','life-b');
insert into public.games(id,title,category) values ('connect_four','Connect Four','grid_strategy');
do $test$
declare
  a uuid := '00000000-0000-0000-0000-000000000081';
  b uuid := '00000000-0000-0000-0000-000000000082';
  m uuid;
  h jsonb;
  col jsonb;
  s jsonb;
  t jsonb;
  v integer;
  next_turn integer;
  role_name text;
begin
  foreach role_name in array array['anon','authenticated','service_role'] loop
    if has_function_privilege(role_name,'private.enforce_match_lifecycle()','EXECUTE') then
      raise exception 'lifecycle trigger privilege leaked';
    end if;
  end loop;
  foreach h in array array[
    '[0,0,1,1,2,2,3]'::jsonb,
    '[6,0,6,1,5,2,5,3]'::jsonb,
    '[2,2,2,6,5,1,3,6,2,6,0,1,5,0,3,4,2,2,5,4,3,1,1,4,4,0,6,3,1,3,0,3,1,0,6,5,4,0,4,6,5,5]'::jsonb,
    '[4,3]'::jsonb
  ] loop
    insert into public.matches(game_id,creator_id,status,game_mode) values ('connect_four',a,'pending','online') returning id into m;
    insert into public.match_players(match_id,seat_index,user_id,status) values (m,0,a,'active'),(m,1,b,'active');
    begin update public.matches set active_seat=null where id=m;
      raise exception 'legacy null turn accepted'; exception when check_violation then null; end;
    s:=private.connect_four_v1_replay('[]');
    update public.matches set engine_id='connect_four',rules_version=1,status='active',version=2,public_state=s where id=m;
    v:=2;
    begin update public.matches set active_seat=null where id=m;
      raise exception 'active null turn accepted'; exception when sqlstate '55000' then null; end;
    begin update public.matches set status='completed',active_seat=null,version=3 where id=m;
      raise exception 'premature completion accepted'; exception when sqlstate '55000' then null; end;
    begin update public.matches set public_state=s || '{"winner_seat":0}'::jsonb,version=3 where id=m;
      raise exception 'forged result accepted'; exception when sqlstate '55000' then null; end;
    begin update public.matches set public_state=private.connect_four_v1_replay('[0,1]'),version=3 where id=m;
      raise exception 'multi-move jump accepted'; exception when sqlstate '55000' then null; end;
    begin update public.matches set status='cancelled',active_seat=null,version=3,public_state=private.connect_four_v1_replay('[0]') where id=m;
      raise exception 'cancellation altered history'; exception when sqlstate '55000' then null; end;
    begin update public.matches set creator_id=b where id=m;
      raise exception 'creator reassignment accepted'; exception when sqlstate '55000' then null; end;
    for col in select value from jsonb_array_elements(h) loop
      t:=private.connect_four_v1_apply(s,(s->>'next_seat')::int,jsonb_build_object('column',col));
      next_turn:=(t->>'next_seat')::int;
      begin update public.matches set public_state=t,active_seat=next_turn,status=case when next_turn is null then 'completed' else 'active' end,version=v where id=m;
        raise exception 'move without version increment accepted'; exception when sqlstate '55000' then null; end;
      if next_turn is null then
        begin update public.matches set public_state=t,active_seat=0,status='active',version=v+1 where id=m;
          raise exception 'terminal state left active'; exception when sqlstate '55000' then null; end;
      end if;
      update public.matches set public_state=t,active_seat=next_turn,status=case when next_turn is null then 'completed' else 'active' end,version=v+1 where id=m;
      v:=v+1; s:=t;
    end loop;
    if h='[4,3]'::jsonb then
      update public.matches set status='cancelled',active_seat=null,version=v+1 where id=m;
      v:=v+1;
      if not exists(select 1 from public.matches where id=m and status='cancelled' and active_seat is null and version=v and public_state=s) then
        raise exception 'bad cancellation state'; end if;
    else
      if not exists(select 1 from public.matches where id=m and status='completed' and active_seat is null and version=v and public_state=s) then
        raise exception 'bad completed state'; end if;
    end if;
    begin update public.matches set status='active',active_seat=0,public_state=private.connect_four_v1_replay('[]'),version=v+1 where id=m;
      raise exception 'terminal restart accepted'; exception when sqlstate '55000' then null; end;
    begin update public.matches set version=v+1 where id=m;
      raise exception 'terminal version drift accepted'; exception when sqlstate '55000' then null; end;
  end loop;
  raise notice 'PASS: authoritative match lifecycle, both winners, draw, cancellation and transition guards';
end $test$;
rollback;
