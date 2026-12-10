-- Run after the base migrations, move release candidate, and rules overlay.
begin;
insert into auth.users(id) values
 ('75000000-0000-0000-0000-000000000001'),
 ('75000000-0000-0000-0000-000000000002'),
 ('75000000-0000-0000-0000-000000000003');
insert into public.profiles(id,display_name) values
 ('75000000-0000-0000-0000-000000000001','X'),
 ('75000000-0000-0000-0000-000000000002','O'),
 ('75000000-0000-0000-0000-000000000003','Spectator');
insert into public.games(id,title,category) values ('tic-tac-toe','Tic-tac-toe','grid_strategy');
insert into public.matches(id,game_id,creator_id,status)
values ('75100000-0000-0000-0000-000000000001','tic-tac-toe','75000000-0000-0000-0000-000000000001','active');
insert into public.match_players(match_id,seat_index,user_id,status) values
 ('75100000-0000-0000-0000-000000000001',0,'75000000-0000-0000-0000-000000000001','active'),
 ('75100000-0000-0000-0000-000000000001',1,'75000000-0000-0000-0000-000000000002','active');

set local role authenticated;
select set_config('request.jwt.claim.sub','75000000-0000-0000-0000-000000000001',true);
do $$
declare
  match uuid := '75100000-0000-0000-0000-000000000001';
  action uuid := '75200000-0000-0000-0000-000000000001';
  first_ack jsonb;
  won_ack jsonb;
begin
  begin
    insert into public.matches(game_id,creator_id,status,public_state)
    values ('tic-tac-toe',auth.uid(),'active','{"board":"XXX------"}');
    raise exception 'Client seeded a board';
  exception when sqlstate '42501' then null; end;
  begin
    update public.matches set public_state = '{"board":"XXX------"}' where id=match;
    raise exception 'Direct board update succeeded';
  exception when sqlstate '42501' then null; end;
  begin
    perform public.submit_move(match,action,1,'{"board":"XX-------"}',1,null);
    raise exception 'Two-square move succeeded';
  exception when sqlstate '22023' then null; end;
  begin
    perform public.submit_move(match,action,1,'{"board":"O--------"}',1,null);
    raise exception 'Wrong mark succeeded';
  exception when sqlstate '22023' then null; end;
  begin
    perform public.submit_move(match,action,1,'{"board":"X--------"}',0,null);
    raise exception 'Same-seat pass succeeded';
  exception when sqlstate '22023' then null; end;
  begin
    perform public.submit_move(match,action,1,'{"board":"X--------"}',1,'{}');
    raise exception 'Private state succeeded';
  exception when sqlstate '22023' then null; end;
  first_ack := public.submit_move(match,action,1,'{"board":"X--------"}',1,null);
  if (first_ack->>'version')::integer is distinct from 2 then raise exception 'Wrong initial receipt'; end if;

  perform set_config('request.jwt.claim.sub','75000000-0000-0000-0000-000000000003',true);
  begin
    perform public.submit_move(match,gen_random_uuid(),2,'{"board":"X--O-----"}',0,null);
    raise exception 'Spectator moved';
  exception when sqlstate '42501' then null; end;

  perform set_config('request.jwt.claim.sub','75000000-0000-0000-0000-000000000002',true);
  begin
    perform public.submit_move(match,gen_random_uuid(),2,'{"board":"O--------"}',0,null);
    raise exception 'Overwriting a square succeeded';
  exception when sqlstate '22023' then null; end;
  perform public.submit_move(match,gen_random_uuid(),2,'{"board":"X--O-----"}',0,null);
  perform set_config('request.jwt.claim.sub','75000000-0000-0000-0000-000000000001',true);
  if public.submit_move(match,action,1,'{"board":"X--------"}',1,null) is distinct from first_ack then
    raise exception 'Exact replay receipt changed';
  end if;
  begin
    perform public.submit_move(match,action,1,'{"board":"-X-------"}',1,null);
    raise exception 'Changed action payload succeeded';
  exception when sqlstate '22023' then null; end;
  begin
    perform public.submit_move(match,gen_random_uuid(),1,'{"board":"XX-O-----"}',1,null);
    raise exception 'Stale move succeeded';
  exception when sqlstate '40001' then null; end;
  perform public.submit_move(match,gen_random_uuid(),3,'{"board":"XX-O-----"}',1,null);
  perform set_config('request.jwt.claim.sub','75000000-0000-0000-0000-000000000002',true);
  perform public.submit_move(match,gen_random_uuid(),4,'{"board":"XX-OO----"}',0,null);
  perform set_config('request.jwt.claim.sub','75000000-0000-0000-0000-000000000001',true);
  action := gen_random_uuid();
  won_ack := public.submit_move(match,action,5,'{"board":"XXXOO----"}',1,null);
  if public.submit_move(match,action,5,'{"board":"XXXOO----"}',1,null) is distinct from won_ack then
    raise exception 'Winning receipt changed';
  end if;
  perform set_config('request.jwt.claim.sub','75000000-0000-0000-0000-000000000002',true);
  begin
    perform public.submit_move(match,gen_random_uuid(),6,'{"board":"XXXOOO---"}',0,null);
    raise exception 'Move after a win succeeded';
  exception when sqlstate '22023' then null; end;
end;
$$;
reset role;

do $$
begin
  if (select count(*) from private.match_action_receipts where match_id='75100000-0000-0000-0000-000000000001') <> 5
  then raise exception 'Wrong receipt count'; end if;
  if (select public_state from public.matches where id='75100000-0000-0000-0000-000000000001')
      is distinct from '{"board":"XXXOO----"}'::jsonb then raise exception 'Wrong final board'; end if;
  if (select status from public.matches where id='75100000-0000-0000-0000-000000000001')
      is distinct from 'completed' then raise exception 'Won match remained active'; end if;
end;
$$;
rollback;
