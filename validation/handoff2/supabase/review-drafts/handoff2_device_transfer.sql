-- Review draft. Apply after the Handoff 2 credential-revocation draft.
begin;

alter table public.devices
  add column transfer_recipient_id uuid references public.profiles(id) on delete set null,
  add column transfer_expires_at timestamptz;

alter table public.device_audit_events
  drop constraint device_audit_events_action_check,
  add constraint device_audit_events_action_check check (action in (
    'claimed', 'tracking_enabled', 'tracking_disabled', 'marked_lost',
    'marked_found', 'location_first_fix', 'location_changed',
    'credential_rotated', 'credential_revoked', 'transfer_prepared'
  ));

create or replace function public.prepare_device_transfer(
  p_device_id uuid, p_recipient_id uuid, p_claim_code text
)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_actor uuid := auth.uid();
  v_device public.devices%rowtype;
  v_hash text;
  v_expiry timestamptz;
begin
  if v_actor is null then
    raise exception 'authentication_required' using errcode = '28000';
  end if;
  select * into v_device from public.devices
   where id = p_device_id and owner_id = v_actor for update;
  if not found then
    raise exception 'device_not_owned' using errcode = '42501';
  end if;
  if p_recipient_id is null or p_recipient_id = v_actor
     or coalesce(p_claim_code, '') !~ '^[0-9a-f]{64}$' then
    raise exception 'invalid_transfer_input' using errcode = '22023';
  end if;
  if not exists (select 1 from public.profiles where id = p_recipient_id) then
    raise exception 'recipient_unavailable' using errcode = '22023';
  end if;

  v_hash := encode(extensions.digest(p_claim_code, 'sha256'), 'hex');
  if v_device.transfer_recipient_id = p_recipient_id
     and v_device.transfer_expires_at > now() and v_device.claim_code_hash = v_hash then
    return jsonb_build_object('device_id', p_device_id, 'transfer_expires_at', v_device.transfer_expires_at);
  end if;

  perform public.revoke_device_credential(p_device_id);
  v_expiry := now() + interval '30 minutes';
  update public.devices
     set transfer_recipient_id = p_recipient_id, transfer_expires_at = v_expiry,
         claim_code_hash = v_hash, friendly_name = 'AmuSlate',
         last_seen_at = null, last_resolved_zone = null, last_location_lat = null,
         last_location_lon = null, last_location_accuracy_m = null,
         last_location_confidence = null, last_location_provider = null,
         last_location_observed_at = null
   where id = p_device_id;

  insert into public.device_audit_events(device_id, owner_id, actor_id, action)
  values (p_device_id, v_actor, v_actor, 'transfer_prepared');
  return jsonb_build_object('device_id', p_device_id, 'transfer_expires_at', v_expiry);
end;
$$;

create or replace function public.claim_device(
  p_hardware_uid text,
  p_claim_code text,
  p_friendly_name text default null
)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_uid uuid := auth.uid();
  v_device public.devices%rowtype;
  v_token text;
begin
  if v_uid is null then raise exception 'authentication_required' using errcode = '28000'; end if;
  if length(coalesce(p_hardware_uid, '')) not between 4 and 128
     or length(coalesce(p_claim_code, '')) not between 16 and 256 then
    raise exception 'invalid_claim_input' using errcode = '22023';
  end if;

  v_token := encode(extensions.gen_random_bytes(32), 'hex');
  update public.devices d
     set owner_id = v_uid,
         friendly_name = coalesce(nullif(btrim(p_friendly_name), ''), d.friendly_name),
         credential_hash = encode(extensions.digest(v_token, 'sha256'), 'hex'),
         credential_issued_at = now(),
         claim_code_hash = null,
         location_tracking_enabled = false,
         is_lost = false,
         request_location_next_wake = false,
         transfer_recipient_id = null,
         transfer_expires_at = null
   where d.hardware_uid = p_hardware_uid
     and ((d.owner_id is null and d.transfer_recipient_id is null and d.transfer_expires_at is null)
          or (d.transfer_recipient_id = v_uid and d.transfer_expires_at > now()))
     and d.claim_code_hash = encode(extensions.digest(p_claim_code, 'sha256'), 'hex')
   returning d.* into v_device;

  if not found then raise exception 'device_claim_failed' using errcode = '42501'; end if;

  insert into public.device_audit_events(device_id, owner_id, actor_id, action)
  values (v_device.id, v_uid, v_uid, 'claimed');

  return jsonb_build_object('device_id', v_device.id, 'device_token', v_token);
end;
$$;

revoke all on function public.prepare_device_transfer(uuid, uuid, text) from public, anon, authenticated;
grant execute on function public.prepare_device_transfer(uuid, uuid, text) to authenticated;

commit;
