-- Isolated PostgreSQL only. All test grants, writes, and audit rows roll back.
begin;
insert into public.games(id,title,category,min_players,max_players,supported_modes)
  values ('admin-test','Admin test','grid_strategy',2,2,array['online']);

do $test$
declare
  grouper uuid:=gen_random_uuid();
  restrictor uuid:=gen_random_uuid();
  auditor uuid:=gen_random_uuid();
  other_admin uuid:=gen_random_uuid();
  target uuid:=gen_random_uuid();
  stranger uuid:=gen_random_uuid();
  fixture_group uuid;
  group_rule uuid;
  user_rule uuid;
  audit_page jsonb;
  next_page jsonb;
  total bigint;
  role_name text;
begin
  insert into auth.users(id) values(grouper),(restrictor),(auditor),(other_admin),(target),(stranger);
  insert into public.profiles(id,display_name,role) values
    (grouper,'group-manager','admin'),(restrictor,'restriction-manager','admin'),(auditor,'audit-reader','admin'),
    (other_admin,'unscoped-admin','admin'),(target,'ordinary-target','user'),(stranger,'unrelated-player','user');

  foreach role_name in array array['anon','authenticated','service_role','amuslate_ai_worker'] loop
    if has_table_privilege(role_name,'private.admin_permissions','SELECT,INSERT,UPDATE,DELETE')
       or has_table_privilege(role_name,'private.admin_audit_events','SELECT,INSERT,UPDATE,DELETE,TRUNCATE')
       or has_function_privilege(role_name,'private.set_admin_permission(uuid,text,boolean)','EXECUTE')
    then raise exception 'admin trust boundary leaked to %',role_name; end if;
  end loop;
  if has_function_privilege('anon','public.admin_create_group(text,text)','EXECUTE')
     or has_function_privilege('service_role','public.admin_audit_page(bigint,integer)','EXECUTE')
     or has_table_privilege('authenticated','public.groups','INSERT,UPDATE,DELETE,TRUNCATE')
     or has_table_privilege('authenticated','public.group_members','INSERT,UPDATE,DELETE,TRUNCATE')
     or has_table_privilege('authenticated','public.game_restrictions','INSERT,UPDATE,DELETE,TRUNCATE')
  then raise exception 'legacy or unauthenticated admin path retained'; end if;

  begin
    perform private.set_admin_permission(target,'groups.manage',true);
    raise exception 'ordinary player granted administrative scope';
  exception when insufficient_privilege then null; end;
  if not private.set_admin_permission(grouper,'groups.manage',true)
     or private.set_admin_permission(grouper,'groups.manage',true)
     or not private.set_admin_permission(restrictor,'restrictions.manage',true)
     or not private.set_admin_permission(auditor,'audit.read',true)
  then raise exception 'incorrect operator enrollment'; end if;

  select count(*) into total from private.admin_audit_events;
  set local role authenticated;
  perform set_config('request.jwt.claim.sub',other_admin::text,true);
  begin perform public.admin_create_group('Unauthorized'); raise exception 'unscoped admin wrote group';
  exception when insufficient_privilege then null; end;
  perform set_config('request.jwt.claim.sub',target::text,true);
  begin perform public.admin_create_group('Unauthorized'); raise exception 'player wrote group';
  exception when insufficient_privilege then null; end;

  perform set_config('request.jwt.claim.sub',grouper::text,true);
  begin
    insert into public.groups(name,created_by) values ('bypass',grouper);
    raise exception 'direct group write succeeded';
  exception when insufficient_privilege then null; end;
  begin perform public.admin_create_group('  '); raise exception 'empty group accepted';
  exception when invalid_parameter_value then null; end;
  fixture_group:=public.admin_create_group('  Private title  ','private audit marker');
  if not public.admin_update_group(fixture_group,'Renamed group','private audit marker')
     or public.admin_update_group(fixture_group,'Renamed group','private audit marker')
     or not public.admin_set_group_member(fixture_group,target,true)
     or public.admin_set_group_member(fixture_group,target,true)
  then raise exception 'group writes or no-op semantics failed'; end if;
  begin perform public.admin_create_game_restriction('admin-test',target,null); raise exception 'group scope wrote policy';
  exception when insufficient_privilege then null; end;
  begin perform public.admin_audit_page(); raise exception 'group scope viewed audit';
  exception when insufficient_privilege then null; end;

  perform set_config('request.jwt.claim.sub',restrictor::text,true);
  if not exists(select 1 from public.groups where id=fixture_group)
     or exists(select 1 from public.group_members gm where gm.group_id=fixture_group) then
    raise exception 'restriction operator cannot resolve groups or sees unrelated membership';
  end if;
  begin perform public.admin_set_group_member(fixture_group,stranger,true); raise exception 'restriction scope edited group';
  exception when insufficient_privilege then null; end;
  begin perform public.admin_create_game_restriction('admin-test',target,fixture_group); raise exception 'two targets accepted';
  exception when invalid_parameter_value then null; end;
  group_rule:=public.admin_create_game_restriction('admin-test',null,fixture_group,'private audit marker');
  user_rule:=public.admin_create_game_restriction('admin-test',target,null,'initial reason');
  if not public.admin_update_game_restriction(user_rule,'updated') or public.admin_update_game_restriction(user_rule,'updated')
  then raise exception 'restriction edit or no-op failed'; end if;

  perform set_config('request.jwt.claim.sub',target::text,true);
  if (select count(*) from public.game_restrictions where id in (group_rule,user_rule))<>2
     or not exists(select 1 from public.groups where id=fixture_group) then
    raise exception 'own group and effective restriction visibility changed';
  end if;
  perform set_config('request.jwt.claim.sub',stranger::text,true);
  if exists(select 1 from public.game_restrictions where id in (group_rule,user_rule))
     or exists(select 1 from public.groups where id=fixture_group) then
    raise exception 'unrelated user saw policy details';
  end if;

  perform set_config('request.jwt.claim.sub',grouper::text,true);
  begin perform public.admin_delete_group(fixture_group); raise exception 'group deletion bypassed linked restriction';
  exception when sqlstate '55000' then null; end;
  perform set_config('request.jwt.claim.sub',restrictor::text,true);
  if not public.admin_delete_game_restriction(group_rule) or public.admin_delete_game_restriction(group_rule) then
    raise exception 'restriction deletion failed';
  end if;
  perform set_config('request.jwt.claim.sub',grouper::text,true);
  if not public.admin_delete_group(fixture_group) or public.admin_delete_group(fixture_group) then
    raise exception 'group deletion failed';
  end if;

  perform set_config('request.jwt.claim.sub',auditor::text,true);
  audit_page:=public.admin_audit_page(null,3);
  next_page:=public.admin_audit_page((audit_page->2->>'id')::bigint,3);
  if jsonb_array_length(audit_page)<>3 or jsonb_array_length(next_page)<>3
     or (next_page->0->>'id')::bigint >= (audit_page->2->>'id')::bigint
     or audit_page::text like '%private audit marker%' or next_page::text like '%private audit marker%'
  then raise exception 'audit pagination or data minimization failed'; end if;
  begin delete from private.admin_audit_events; raise exception 'auditor could delete journal';
  exception when insufficient_privilege then null; end;
  begin perform public.admin_set_group_member(fixture_group,stranger,true); raise exception 'auditor wrote group';
  exception when insufficient_privilege then null; end;
  reset role;

  if (select count(*) from private.admin_audit_events)<>total+9
    or exists(select 1 from private.admin_audit_events where before_state::text like '%private audit marker%'
      or after_state::text like '%private audit marker%')
    or not exists(select 1 from private.admin_audit_events where actor_id=grouper and resource='group_members'
      and operation='delete' and before_state->>'account_id'=target::text)
    or not exists(select 1 from private.admin_audit_events where actor_id=restrictor and resource='game_restrictions'
      and operation='update' and changed_fields=array['reason'] and after_state->>'restriction_id'=user_rule::text)
  then raise exception 'atomic audit coverage or actor attribution failed'; end if;

  begin
    set local role authenticated;
    perform set_config('request.jwt.claim.sub',grouper::text,true);
    perform public.admin_create_group('Rolled back');
    raise exception 'simulate aborted command' using errcode='ZX001';
  exception when sqlstate 'ZX001' then null; end;
  if (select count(*) from private.admin_audit_events)<>total+9
     or exists(select 1 from public.groups where name='Rolled back') then
    raise exception 'rolled-back command left audit or group state';
  end if;

  perform set_config('request.jwt.claim.sub','',true);
  update public.profiles set role='user' where id=grouper;
  update public.profiles set role='admin' where id=grouper;
  if exists(select 1 from private.admin_permissions where account_id=grouper)
     or not exists(select 1 from private.admin_audit_events where resource='admin_permissions'
       and operation='delete' and before_state->>'account_id'=grouper::text)
  then raise exception 'demotion preserved scope or was not audited'; end if;
  set local role authenticated;
  perform set_config('request.jwt.claim.sub',grouper::text,true);
  begin perform public.admin_create_group('Stale privilege'); raise exception 'promotion revived prior scope';
  exception when insufficient_privilege then null; end;
  reset role;

  perform set_config('request.jwt.claim.sub','',true);
  set local role amuslate_auth_admin_test;
  delete from auth.users where id=target;
  reset role;
  if exists(select 1 from public.game_restrictions where id=user_rule)
     or not exists(select 1 from private.admin_audit_events where actor_id is null and resource='game_restrictions'
       and operation='delete' and before_state->>'restriction_id'=user_rule::text)
  then raise exception 'account cascade was not audited'; end if;

  raise notice 'PASS: scoped administration, revoked direct writes, role demotion, audit and account cascades';
end $test$;
rollback;
