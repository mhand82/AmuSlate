begin;
insert into auth.users(id) values
 ('76000000-0000-0000-0000-000000000001'),
 ('76000000-0000-0000-0000-000000000002'),
 ('76000000-0000-0000-0000-000000000003'),
 ('76000000-0000-0000-0000-000000000004');
insert into public.profiles(id,display_name) values
 ('76000000-0000-0000-0000-000000000001','First'),
 ('76000000-0000-0000-0000-000000000002','Second'),
 ('76000000-0000-0000-0000-000000000003','Waiting');
insert into private.tic_tac_toe_queue values
 ('76000000-0000-0000-0000-000000000003',now()-interval '3 minutes',now()-interval '1 minute',null);

set local role anon;
do $$
begin
  begin
    perform public.tic_tac_toe_matchmaking();
    raise exception 'Anonymous caller was admitted';
  exception when insufficient_privilege then null; end;
end;
$$;
set local role authenticated;
do $$
declare
  first_player text := '76000000-0000-0000-0000-000000000001';
  second_player text := '76000000-0000-0000-0000-000000000002';
  outsider text := '76000000-0000-0000-0000-000000000003';
  assignment jsonb;
  match uuid;
begin
  perform set_config('request.jwt.claim.sub','76000000-0000-0000-0000-000000000004',true);
  begin
    perform public.tic_tac_toe_matchmaking();
    raise exception 'Caller without profile was admitted';
  exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',first_player,true);
  if public.tic_tac_toe_matchmaking()->>'status' is distinct from 'waiting'
     or public.tic_tac_toe_matchmaking()->>'status' is distinct from 'waiting' then
    raise exception 'Expired player or self was paired';
  end if;
  if public.tic_tac_toe_matchmaking(true)->>'status' is distinct from 'cancelled' then
    raise exception 'Cancel failed';
  end if;
  perform set_config('request.jwt.claim.sub',second_player,true);
  if public.tic_tac_toe_matchmaking()->>'status' is distinct from 'waiting' then
    raise exception 'Cancelled player was paired';
  end if;
  perform set_config('request.jwt.claim.sub',first_player,true);
  assignment := public.tic_tac_toe_matchmaking();
  match := (assignment->>'match_id')::uuid;
  if match is null or public.tic_tac_toe_matchmaking() is distinct from assignment then
    raise exception 'Assignment missing or retry changed it';
  end if;
  perform set_config('request.jwt.claim.sub',second_player,true);
  if public.tic_tac_toe_matchmaking(true) is distinct from assignment then
    raise exception 'Waiting player missed the assignment during cancellation';
  end if;
  perform public.submit_move(match,gen_random_uuid(),1,'{"board":"X--------"}',1,null);
  perform set_config('request.jwt.claim.sub', first_player,true);
  perform public.submit_move(match,gen_random_uuid(),2,'{"board":"X---O----"}',0,null);
  if not exists(select 1 from public.matches where id=match and version=3) then
    raise exception 'Matched players could not read latest state';
  end if;
  perform set_config('request.jwt.claim.sub', outsider,true);
  if exists(select 1 from public.matches where id=match)
     or public.tic_tac_toe_matchmaking()->>'status' is distinct from 'waiting' then
    raise exception 'Outside caller saw a match or was paired with a matched player';
  end if;
end;
$$;
rollback;
