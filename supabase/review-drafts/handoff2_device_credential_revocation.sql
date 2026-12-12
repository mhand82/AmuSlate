-- Review draft. Apply after the existing device security migration.
begin;

alter table public.device_audit_events
  drop constraint device_audit_events_action_check,
  add constraint device_audit_events_action_check check (action in (
    'claimed', 'tracking_enabled', 'tracking_disabled', 'marked_lost',
    'marked_found', 'location_first_fix', 'location_changed',
    'credential_rotated', 'credential_revoked'
  ));

create or replace function public.revoke_device_credential(p_device_id uuid)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_actor uuid := auth.uid();
  v_device public.devices%rowtype;
begin
  if v_actor is null then
    raise exception 'authentication_required' using errcode = '28000';
  end if;
  select * into v_device from public.devices
   where id = p_device_id and owner_id = v_actor for update;
  if not found then
    raise exception 'device_not_owned' using errcode = '42501';
  end if;

  update public.devices
     set credential_hash = null, credential_issued_at = null, claim_code_hash = null,
         location_tracking_enabled = false, is_lost = false, request_location_next_wake = false,
         candidate_location_lat = null, candidate_location_lon = null,
         candidate_location_count = 0, candidate_location_last_seen_at = null
   where id = p_device_id;

  update public.device_alert_outbox
     set status = 'failed', claimed_at = null, last_error = 'device_credential_revoked'
   where device_id = p_device_id and status in ('pending', 'sending');

  if v_device.credential_hash is not null then
    insert into public.device_audit_events(device_id, owner_id, actor_id, action)
    values (p_device_id, v_actor, v_actor, 'credential_revoked');
  end if;
  return jsonb_build_object('device_id', p_device_id, 'revoked', true);
end;
$$;

revoke all on function public.revoke_device_credential(uuid) from public, anon, authenticated;
grant execute on function public.revoke_device_credential(uuid) to authenticated;

commit;
