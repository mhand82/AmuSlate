-- NONDEPLOYABLE DEVELOPMENT DRAFT. Scoped recovery and owner-only location data.
begin;

alter table private.admin_permissions drop constraint admin_permissions_permission_check,
  add constraint admin_permissions_permission_check check (
    permission in ('groups.manage','restrictions.manage','audit.read','devices.provision','devices.recover')
  );

create or replace function private.set_admin_permission(p_account_id uuid,p_permission text,p_enabled boolean)
returns boolean language plpgsql security invoker set search_path='' as $grant$
begin
  if p_account_id is null or p_permission is null or p_enabled is null
     or p_permission not in ('groups.manage','restrictions.manage','audit.read','devices.provision','devices.recover')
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

-- Provisioning grants expose only unowned inventory through a narrow RPC.
-- Raw scan records and normalized coordinates are never a benefit of a scope.
drop policy devices_admin_policy on public.devices;
alter policy devices_owner_select_policy on public.devices using (owner_id=(select auth.uid()));
drop policy device_checkins_admin_select_policy on public.device_checkins;
alter policy device_location_events_owner_select on public.device_location_events
  using (owner_id=(select auth.uid()));
alter policy device_audit_events_owner_select on public.device_audit_events
  using (owner_id=(select auth.uid()));

create function public.admin_list_unpaired_devices(p_limit integer default 20,p_before_device_id uuid default null)
returns jsonb language plpgsql security definer set search_path='' as $inventory$
declare result jsonb;
begin
  perform private.require_admin_permission('devices.provision');
  if p_limit is null or p_limit not between 1 and 50 then raise exception 'invalid_device_page' using errcode='22023'; end if;
  select coalesce(jsonb_agg(page order by page.device_id desc),'[]'::jsonb) into result
  from (
    select d.id as device_id,d.hardware_uid,d.friendly_name
    from public.devices d where d.owner_id is null and (p_before_device_id is null or d.id<p_before_device_id)
    order by d.id desc limit p_limit
  ) page;
  return result;
end $inventory$;

create function private.require_device_recovery_access(p_device_id uuid)
returns void language plpgsql security invoker set search_path='' as $gate$
declare actor uuid:=auth.uid(); owner uuid;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  select owner_id into owner from public.devices where id=p_device_id for update;
  if not found or owner is null then raise exception 'device_not_owned' using errcode='42501'; end if;
  if owner<>actor then perform private.require_admin_permission('devices.recover'); end if;
end $gate$;

-- Reuse the existing locked consent, alert cancellation and audit behavior.
alter function public.set_device_location_tracking(uuid,boolean) rename to set_device_location_tracking_with_consent;
alter function public.set_device_location_tracking_with_consent(uuid,boolean) set schema private;
alter function public.set_device_lost(uuid,boolean) rename to set_device_lost_with_consent;
alter function public.set_device_lost_with_consent(uuid,boolean) set schema private;
alter function public.request_device_location_once(uuid) rename to request_device_location_once_with_consent;
alter function public.request_device_location_once_with_consent(uuid) set schema private;

create function public.set_device_location_tracking(p_device_id uuid,p_enabled boolean)
returns void language plpgsql security definer set search_path='' as $tracking$
begin
  perform private.require_device_recovery_access(p_device_id);
  perform private.set_device_location_tracking_with_consent(p_device_id,p_enabled);
end $tracking$;

create function public.set_device_lost(p_device_id uuid,p_is_lost boolean)
returns jsonb language plpgsql security definer set search_path='' as $lost$
begin
  perform private.require_device_recovery_access(p_device_id);
  return private.set_device_lost_with_consent(p_device_id,p_is_lost);
end $lost$;

create function public.request_device_location_once(p_device_id uuid)
returns jsonb language plpgsql security definer set search_path='' as $once$
begin
  perform private.require_device_recovery_access(p_device_id);
  return private.request_device_location_once_with_consent(p_device_id);
end $once$;

revoke all on function private.require_device_recovery_access(uuid),
  private.set_device_location_tracking_with_consent(uuid,boolean),
  private.set_device_lost_with_consent(uuid,boolean),private.request_device_location_once_with_consent(uuid),
  public.set_device_location_tracking(uuid,boolean),public.set_device_lost(uuid,boolean),
  public.request_device_location_once(uuid),public.admin_list_unpaired_devices(integer,uuid)
  from public,anon,authenticated,service_role,amuslate_ai_worker;
grant execute on function public.set_device_location_tracking(uuid,boolean),public.set_device_lost(uuid,boolean),
  public.request_device_location_once(uuid),public.admin_list_unpaired_devices(integer,uuid) to authenticated;
commit;
