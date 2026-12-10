-- Exercise account enrollment and preferences through temporary test grants.
begin;

do $acl$
declare role_name text;
begin
  foreach role_name in array array['anon','authenticated','service_role','amuslate_ai_worker'] loop
    if has_function_privilege(role_name,'public.get_my_account()','EXECUTE')
       or has_function_privilege(role_name,'public.register_player_account(text,text,text,text)','EXECUTE')
       or has_function_privilege(role_name,'public.set_my_display_preference(text)','EXECUTE')
       or has_function_privilege(role_name,'public.find_player_by_username(text)','EXECUTE')
       or has_table_privilege(role_name,'private.account_details','SELECT,INSERT,UPDATE,DELETE')
    then raise exception 'account endpoint or private data exposed to %',role_name; end if;
  end loop;
  if has_column_privilege('authenticated','public.profiles','display_name','INSERT,UPDATE') then
    raise exception 'legacy display_name writes bypass registration';
  end if;
end $acl$;

grant execute on function public.get_my_account(),public.register_player_account(text,text,text,text),
  public.set_my_display_preference(text),public.find_player_by_username(text),
  public.start_authoritative_match(uuid,uuid,integer),public.get_authoritative_match(uuid),
  public.quit_authoritative_match(uuid,uuid,integer) to authenticated;

insert into public.games(id,title,category,min_players,max_players,supported_modes)
  values ('connect_four','Connect Four','grid_strategy',2,2,array['online']);

create function pg_temp.make_match(creator uuid,invitee uuid) returns uuid language plpgsql as $$
declare match uuid;
begin
  perform set_config('request.jwt.claim.sub',creator::text,true);
  match:=(public.create_match(gen_random_uuid(),'connect_four','online',array[invitee])->>'match_id')::uuid;
  perform set_config('request.jwt.claim.sub',invitee::text,true);
  perform public.accept_match_invitation(match);
  perform set_config('request.jwt.claim.sub',creator::text,true);
  perform public.start_authoritative_match(match,gen_random_uuid(),2);
  return match;
end $$;

do $test$
declare
  a uuid:=gen_random_uuid();
  b uuid:=gen_random_uuid();
  c uuid:=gen_random_uuid();
  d uuid:=gen_random_uuid();
  e uuid:=gen_random_uuid();
  f uuid:=gen_random_uuid();
  unicode_a uuid:=gen_random_uuid();
  unicode_b uuid:=gen_random_uuid();
  placeholder_player uuid:=gen_random_uuid();
  unregistered uuid:=gen_random_uuid();
  matt_match uuid;
  pending_names_match uuid;
  m uuid;
  details jsonb;
  projection jsonb;
begin
  insert into auth.users(id) values (a),(b),(c),(d),(e),(f),(unicode_a),(unicode_b),(placeholder_player),(unregistered);
  insert into public.profiles(id,display_name,stay_logged_in_default)
    values (c,'Private Legacy John',true);

  set local role authenticated;
  perform set_config('request.jwt.claim.sub',unregistered::text,true);
  if public.get_my_account() is not null or exists(select 1 from public.games where id='connect_four') then
    raise exception 'unregistered Auth account accessed application data';
  end if;
  begin
    perform public.register_player_account('  ','Placeholder','unregistered');
    raise exception 'missing first name accepted';
  exception when invalid_parameter_value then null;
  end;
  begin
    perform public.register_player_account('Incomplete',null,'unregistered');
    raise exception 'missing last name accepted';
  exception when invalid_parameter_value then null;
  end;
  begin
    perform public.register_player_account('Incomplete','Name',null);
    raise exception 'missing username accepted';
  exception when invalid_parameter_value then null;
  end;

  perform set_config('request.jwt.claim.sub',a::text,true);
  details:=public.register_player_account(' Matt ','Hand','MattH','first_name');
  if details->>'first_name' is distinct from 'Matt' or details->>'last_name' is distinct from 'Hand'
     or details->>'account_id' is distinct from a::text
     or public.register_player_account('Matt','Hand','MattH','first_name') is distinct from details
  then raise exception 'registration did not preserve account identity or retry'; end if;
  begin
    perform public.register_player_account('Matt','Hand','OtherUser','first_name');
    raise exception 'registration retry silently changed identity fields';
  exception when invalid_parameter_value then null;
  end;
  perform set_config('request.jwt.claim.sub',b::text,true);
  begin
    perform public.register_player_account('Matt','Huff','matth','first_name');
    raise exception 'case-insensitive duplicate username accepted';
  exception when unique_violation then null;
  end;
  if public.get_my_account() is not null or exists(select 1 from public.profiles where id=b) then
    raise exception 'failed username reservation left an account';
  end if;
  perform public.register_player_account('Matt','Huff','mHuff','first_name');
  perform set_config('request.jwt.claim.sub',c::text,true);
  details:=public.register_player_account('John','Smith','JohnSmith','first_name');
  if details->'stay_logged_in_default' is distinct from 'true'::jsonb
     or not exists(select 1 from public.profiles where id=c and display_name='Private Legacy John')
  then raise exception 'legacy account enrollment overwrote settings'; end if;
  perform set_config('request.jwt.claim.sub',d::text,true);
  perform public.register_player_account('mATT','HAND','HandTwin','first_name');
  perform set_config('request.jwt.claim.sub',e::text,true);
  details:=public.register_player_account('Riley','Frost','MATT');
  if details->>'display_preference' is distinct from 'username' then
    raise exception 'default preference exposed first name';
  end if;
  perform set_config('request.jwt.claim.sub',f::text,true);
  perform public.register_player_account('matth','Vega','VegaPlayer','first_name');
  perform set_config('request.jwt.claim.sub',unicode_a::text,true);
  perform public.register_player_account('Élodie','Wren','ElodieW','first_name');
  perform set_config('request.jwt.claim.sub',unicode_b::text,true);
  perform public.register_player_account(U&'E\0301LODIE','Finch','ElodieF','first_name');
  perform set_config('request.jwt.claim.sub',placeholder_player::text,true);
  perform public.register_player_account('AI 2','North','NorthAI','first_name');

  perform set_config('request.jwt.claim.sub',a::text,true);
  details:=public.find_player_by_username('jOhNsMiTh');
  if details is distinct from jsonb_build_object('account_id',c,'username','JohnSmith')
    or public.find_player_by_username('Smith') is not null
    or exists(select 1 from public.profiles where id=c)
  then raise exception 'directory exposed a real name or private profile'; end if;

  matt_match:=pg_temp.make_match(a,b);
  projection:=public.get_authoritative_match(matt_match)->'seats';
  if projection->0->>'display_name' is distinct from 'Matt Hand'
     or projection->1->>'display_name' is distinct from 'Matt Huff'
  then raise exception 'first-name collision did not display full names: %',projection; end if;

  m:=pg_temp.make_match(a,c);
  projection:=public.get_authoritative_match(m)->'seats';
  if projection->0->>'display_name' is distinct from 'Matt'
     or projection->1->>'display_name' is distinct from 'John'
  then raise exception 'distinct first names exposed last names: %',projection; end if;

  m:=pg_temp.make_match(a,d);
  projection:=public.get_authoritative_match(m)->'seats';
  if projection->0->>'display_name' is distinct from 'MattH'
     or projection->1->>'display_name' is distinct from 'HandTwin'
  then raise exception 'case-insensitive full names did not fall back: %',projection; end if;

  m:=pg_temp.make_match(a,e);
  projection:=public.get_authoritative_match(m)->'seats';
  if projection->0->>'display_name' is distinct from 'MattH'
     or projection->1->>'display_name' is distinct from 'MATT'
  then raise exception 'username and first-name collision not resolved: %',projection; end if;

  m:=pg_temp.make_match(unicode_a,unicode_b);
  projection:=public.get_authoritative_match(m)->'seats';
  if projection->0->>'display_name' is distinct from 'Élodie Wren'
     or projection->1->>'display_name' is distinct from 'ÉLODIE Finch'
  then raise exception 'canonical Unicode collision not resolved: %',projection; end if;

  m:=pg_temp.make_match(placeholder_player,b);
  perform set_config('request.jwt.claim.sub',b::text,true);
  perform public.quit_authoritative_match(m,gen_random_uuid(),3);
  perform set_config('request.jwt.claim.sub',placeholder_player::text,true);
  projection:=public.get_authoritative_match(m)->'seats';
  if projection->0->>'display_name' is distinct from 'NorthAI'
     or projection->1->>'display_name' is distinct from 'AI 2'
  then raise exception 'AI seat label collision not resolved: %',projection; end if;

  perform set_config('request.jwt.claim.sub',b::text,true);
  details:=public.set_my_display_preference('username');
  if details->>'display_preference' is distinct from 'username' then
    raise exception 'display preference did not persist';
  end if;
  perform set_config('request.jwt.claim.sub',a::text,true);
  projection:=public.get_authoritative_match(matt_match)->'seats';
  if projection->0->>'display_name' is distinct from 'Matt'
     or projection->1->>'display_name' is distinct from 'mHuff'
  then raise exception 'shared snapshot did not reconcile preference change'; end if;

  reset role;
  insert into public.matches(game_id,creator_id,status) values('connect_four',a,'pending')
    returning id into pending_names_match;
  insert into public.match_players(match_id,seat_index,user_id,status) values
    (pending_names_match,0,a,'active'),(pending_names_match,1,e,'active'),(pending_names_match,2,f,'active');
  projection:=private.get_authoritative_match_seats(pending_names_match);
  if projection->0->>'display_name' is distinct from 'MattH'
     or projection->1->>'display_name' is distinct from 'MATT'
     or projection->2->>'display_name' is distinct from 'VegaPlayer'
  then raise exception 'recursive fallback still has colliding labels: %',projection; end if;

  set local role amuslate_auth_admin_test;
  delete from auth.users where id=c;
  set local role authenticated;
  perform set_config('request.jwt.claim.sub',c::text,true);
  if public.get_my_account() is not null or exists(select 1 from public.games where id='connect_four') then
    raise exception 'erased account retained profile or catalog access';
  end if;
  begin perform public.find_player_by_username('MattH'); raise exception 'erased directory access';
  exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',a::text,true);
  if public.find_player_by_username('JohnSmith') is not null then
    raise exception 'erased username still searchable';
  end if;
  reset role;

  raise notice 'PASS: required registration, case-insensitive usernames, private directory, collision handling, preference sync and erasure';
end $test$;
rollback;
