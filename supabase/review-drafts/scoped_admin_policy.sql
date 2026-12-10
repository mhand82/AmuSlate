-- NONDEPLOYABLE DEVELOPMENT DRAFT. Explicitly enroll operators in isolation.
begin;

create table private.admin_permissions (
  account_id uuid not null references public.profiles(id) on delete cascade,
  permission text not null check (permission in ('groups.manage','restrictions.manage','audit.read','devices.provision')),
  primary key (account_id,permission)
);
alter table private.admin_permissions enable row level security;
revoke all on private.admin_permissions from public,anon,authenticated,service_role,amuslate_ai_worker;

create table private.admin_audit_events (
  id bigint generated always as identity primary key,
  occurred_at timestamptz not null default clock_timestamp(),
  actor_id uuid references private.account_identities(id),
  resource text not null check (resource in ('groups','group_members','game_restrictions','admin_permissions')),
  operation text not null check (operation in ('insert','update','delete')),
  changed_fields text[] not null,
  before_state jsonb,
  after_state jsonb
);
alter table private.admin_audit_events enable row level security;
revoke all on private.admin_audit_events from public,anon,authenticated,service_role,amuslate_ai_worker;
revoke all on sequence private.admin_audit_events_id_seq
  from public,anon,authenticated,service_role,amuslate_ai_worker;

create function private.admin_audit_projection(p_resource text,p_row jsonb)
returns jsonb language sql immutable strict set search_path='' as $projection$
  select case p_resource
    when 'groups' then jsonb_build_object('group_id',p_row->'id','created_by',p_row->'created_by')
    when 'group_members' then jsonb_build_object('group_id',p_row->'group_id',
      'account_id',p_row->'user_id','added_by',p_row->'added_by')
    when 'game_restrictions' then jsonb_build_object('restriction_id',p_row->'id',
      'game_id',p_row->'game_id','account_id',p_row->'target_user_id','group_id',p_row->'target_group_id',
      'created_by',p_row->'created_by')
    when 'admin_permissions' then p_row
  end
$projection$;

create function private.record_admin_policy_change()
returns trigger language plpgsql security definer set search_path='' as $audit$
declare
  actor uuid:=auth.uid();
  previous jsonb;
  next_row jsonb;
  fields text[];
begin
  if tg_op<>'INSERT' then previous:=to_jsonb(old); end if;
  if tg_op<>'DELETE' then next_row:=to_jsonb(new); end if;
  if previous is not distinct from next_row then return null; end if;

  if actor is not null and not exists (
    select 1 from private.account_identities a where a.id=actor and a.retired_at is null
  ) then actor:=null; end if;

  select coalesce(array_agg(key order by key),array[]::text[]) into fields
  from jsonb_object_keys(coalesce(next_row,previous)) as keys(key)
  where previous->key is distinct from next_row->key;

  insert into private.admin_audit_events(actor_id,resource,operation,changed_fields,before_state,after_state)
  values (actor,tg_table_name,lower(tg_op),fields,
    private.admin_audit_projection(tg_table_name,previous),
    private.admin_audit_projection(tg_table_name,next_row));
  return null;
end $audit$;

create trigger audit_groups after insert or update or delete on public.groups
for each row execute function private.record_admin_policy_change();
create trigger audit_group_members after insert or update or delete on public.group_members
for each row execute function private.record_admin_policy_change();
create trigger audit_game_restrictions after insert or update or delete on public.game_restrictions
for each row execute function private.record_admin_policy_change();
create trigger audit_admin_permissions after insert or update or delete on private.admin_permissions
for each row execute function private.record_admin_policy_change();

create function private.has_admin_permission(p_permission text)
returns boolean language sql stable security definer set search_path='' as $allowed$
  select exists (
    select 1 from private.admin_permissions g
    join public.profiles p on p.id=g.account_id and p.role='admin'
    where g.account_id=(select auth.uid()) and g.permission=p_permission
  )
$allowed$;

create function private.require_admin_permission(p_permission text)
returns uuid language plpgsql security invoker set search_path='' as $require$
declare actor uuid:=auth.uid();
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  -- Hold the role and scoped grant through the operation so a concurrent
  -- demotion or revocation takes effect at one well-defined boundary.
  perform 1 from public.profiles where id=actor and role='admin' for share;
  if not found then raise exception 'admin_permission_required' using errcode='42501'; end if;
  perform 1 from private.admin_permissions where account_id=actor and permission=p_permission for share;
  if not found then raise exception 'admin_permission_required' using errcode='42501'; end if;
  return actor;
end $require$;

-- Permission management stays with the database operator. The application
-- cannot mint administrator roles or delegate its own scopes.
create function private.set_admin_permission(p_account_id uuid,p_permission text,p_enabled boolean)
returns boolean language plpgsql security invoker set search_path='' as $grant$
begin
  if p_account_id is null or p_permission is null or p_enabled is null
     or p_permission not in ('groups.manage','restrictions.manage','audit.read','devices.provision')
  then raise exception 'invalid_admin_permission' using errcode='22023'; end if;
  if p_enabled then
    perform 1 from public.profiles where id=p_account_id and role='admin' for share;
    if not found then raise exception 'admin_account_required' using errcode='42501'; end if;
    insert into private.admin_permissions(account_id,permission) values(p_account_id,p_permission)
      on conflict do nothing;
  else
    delete from private.admin_permissions where account_id=p_account_id and permission=p_permission;
  end if;
  return found;
end $grant$;

create function private.clear_demoted_admin_permissions()
returns trigger language plpgsql security invoker set search_path='' as $demote$
begin
  delete from private.admin_permissions where account_id=new.id;
  return null;
end $demote$;
create trigger clear_demoted_admin_permissions after update of role on public.profiles
for each row when (old.role='admin' and new.role<>'admin')
execute function private.clear_demoted_admin_permissions();

-- Lock policy tables in the existing match-admission and account-erasure order.
create function private.lock_policy_changes()
returns void language plpgsql security invoker set search_path='' as $lock$
begin
  lock table public.game_restrictions,public.group_members in row exclusive mode;
end $lock$;

revoke insert,update,delete,truncate on public.groups,public.group_members,public.game_restrictions
  from public,anon,authenticated,service_role,amuslate_ai_worker;
drop policy groups_admin_write_policy on public.groups;
drop policy group_members_admin_write_policy on public.group_members;
drop policy game_restrictions_admin_write_policy on public.game_restrictions;

alter policy groups_select_policy on public.groups using (
  (select private.has_admin_permission('groups.manage'))
  or (select private.has_admin_permission('restrictions.manage'))
  or exists (select 1 from public.group_members gm where gm.group_id=groups.id and gm.user_id=(select auth.uid()))
);
alter policy group_members_select_policy on public.group_members using (
  (select private.has_admin_permission('groups.manage')) or user_id=(select auth.uid())
);
alter policy game_restrictions_select_policy on public.game_restrictions using (
  (select private.has_admin_permission('restrictions.manage'))
  or target_user_id=(select auth.uid())
  or exists (
    select 1 from public.group_members gm
    where gm.group_id=game_restrictions.target_group_id and gm.user_id=(select auth.uid())
  )
);

create function public.admin_create_group(p_name text,p_description text default null)
returns uuid language plpgsql security definer set search_path='' as $create$
declare actor uuid:=private.require_admin_permission('groups.manage'); group_id uuid;
begin
  if p_name is null or char_length(btrim(p_name)) not between 1 and 80
     or btrim(p_name)~'[[:cntrl:]]' or char_length(p_description)>300
  then raise exception 'invalid_group_details' using errcode='22023'; end if;
  insert into public.groups(name,description,created_by)
    values(btrim(p_name),nullif(btrim(p_description),''),actor) returning id into group_id;
  return group_id;
end $create$;

create function public.admin_update_group(p_group_id uuid,p_name text,p_description text default null)
returns boolean language plpgsql security definer set search_path='' as $update$
begin
  perform private.require_admin_permission('groups.manage');
  if p_group_id is null or p_name is null or char_length(btrim(p_name)) not between 1 and 80
     or btrim(p_name)~'[[:cntrl:]]' or char_length(p_description)>300
  then raise exception 'invalid_group_details' using errcode='22023'; end if;
  update public.groups set name=btrim(p_name),description=nullif(btrim(p_description),'')
    where id=p_group_id and (name,description) is distinct from (btrim(p_name),nullif(btrim(p_description),''));
  return found;
end $update$;

create function public.admin_delete_group(p_group_id uuid)
returns boolean language plpgsql security definer set search_path='' as $remove$
begin
  perform private.require_admin_permission('groups.manage');
  if p_group_id is null then raise exception 'invalid_group_id' using errcode='22023'; end if;
  perform private.lock_policy_changes();
  perform 1 from public.groups where id=p_group_id for update;
  if not found then return false; end if;
  if exists (select 1 from public.game_restrictions where target_group_id=p_group_id) then
    raise exception 'group_has_game_restrictions' using errcode='55000';
  end if;
  delete from public.groups where id=p_group_id;
  return found;
end $remove$;

create function public.admin_set_group_member(p_group_id uuid,p_account_id uuid,p_is_member boolean)
returns boolean language plpgsql security definer set search_path='' as $member$
declare actor uuid:=private.require_admin_permission('groups.manage');
begin
  if p_group_id is null or p_account_id is null or p_is_member is null then
    raise exception 'invalid_group_membership' using errcode='22023';
  end if;
  perform private.lock_policy_changes();
  if p_is_member then
    insert into public.group_members(group_id,user_id,added_by) values(p_group_id,p_account_id,actor)
      on conflict (group_id,user_id) do nothing;
  else
    delete from public.group_members where group_id=p_group_id and user_id=p_account_id;
  end if;
  return found;
end $member$;

create function public.admin_create_game_restriction(
  p_game_id text,p_account_id uuid,p_group_id uuid,p_reason text default null
)
returns uuid language plpgsql security definer set search_path='' as $create$
declare actor uuid:=private.require_admin_permission('restrictions.manage'); restriction_id uuid;
begin
  if p_game_id is null or num_nonnulls(p_account_id,p_group_id)<>1 or char_length(p_reason)>300 then
    raise exception 'invalid_game_restriction' using errcode='22023';
  end if;
  perform private.lock_policy_changes();
  insert into public.game_restrictions(game_id,target_user_id,target_group_id,reason,created_by)
    values(p_game_id,p_account_id,p_group_id,nullif(btrim(p_reason),''),actor) returning id into restriction_id;
  return restriction_id;
end $create$;

create function public.admin_update_game_restriction(p_restriction_id uuid,p_reason text)
returns boolean language plpgsql security definer set search_path='' as $update$
begin
  perform private.require_admin_permission('restrictions.manage');
  if p_restriction_id is null or char_length(p_reason)>300 then
    raise exception 'invalid_game_restriction' using errcode='22023';
  end if;
  perform private.lock_policy_changes();
  update public.game_restrictions set reason=nullif(btrim(p_reason),'')
    where id=p_restriction_id and reason is distinct from nullif(btrim(p_reason),'');
  return found;
end $update$;

create function public.admin_delete_game_restriction(p_restriction_id uuid)
returns boolean language plpgsql security definer set search_path='' as $remove$
begin
  perform private.require_admin_permission('restrictions.manage');
  if p_restriction_id is null then raise exception 'invalid_game_restriction' using errcode='22023'; end if;
  perform private.lock_policy_changes();
  delete from public.game_restrictions where id=p_restriction_id;
  return found;
end $remove$;

create function public.admin_audit_page(p_before_id bigint default null,p_limit integer default 20)
returns jsonb language plpgsql security definer set search_path='' as $page$
declare result jsonb;
begin
  perform private.require_admin_permission('audit.read');
  if p_limit is null or p_limit not between 1 and 100 or p_before_id<1 then
    raise exception 'invalid_audit_page' using errcode='22023';
  end if;
  select coalesce(jsonb_agg(to_jsonb(page)||jsonb_build_object('id',page.id::text) order by page.id desc),'[]')
    into result
  from (
    select * from private.admin_audit_events where p_before_id is null or id<p_before_id
    order by id desc limit p_limit
  ) page;
  return result;
end $page$;

revoke all on function private.admin_audit_projection(text,jsonb),private.record_admin_policy_change(),
  private.has_admin_permission(text),private.require_admin_permission(text),
  private.set_admin_permission(uuid,text,boolean),private.clear_demoted_admin_permissions(),private.lock_policy_changes(),
  public.admin_create_group(text,text),public.admin_update_group(uuid,text,text),public.admin_delete_group(uuid),
  public.admin_set_group_member(uuid,uuid,boolean),public.admin_create_game_restriction(text,uuid,uuid,text),
  public.admin_update_game_restriction(uuid,text),public.admin_delete_game_restriction(uuid),
  public.admin_audit_page(bigint,integer)
  from public,anon,authenticated,service_role,amuslate_ai_worker;
grant execute on function private.has_admin_permission(text),
  public.admin_create_group(text,text),public.admin_update_group(uuid,text,text),public.admin_delete_group(uuid),
  public.admin_set_group_member(uuid,uuid,boolean),public.admin_create_game_restriction(text,uuid,uuid,text),
  public.admin_update_game_restriction(uuid,text),public.admin_delete_game_restriction(uuid),
  public.admin_audit_page(bigint,integer) to authenticated;
commit;
