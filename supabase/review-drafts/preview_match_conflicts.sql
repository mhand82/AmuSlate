-- Translate the engine's intentional stale-version rejection at the HTTP boundary.
-- Hasql retries raw serialization failures. Preserve those retries for real DB conflicts.
begin;
create function private.raise_match_http_conflict()
returns void language plpgsql set search_path='' as $$
begin
  raise sqlstate 'PGRST' using
    message='{"code":"40001","message":"stale_match_version","details":null,"hint":null}',
    detail='{"status":409,"headers":{}}';
end $$;
revoke all on function private.raise_match_http_conflict() from public,anon,authenticated,service_role;

create or replace function public.start_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language plpgsql volatile security definer set search_path='' as $$
begin
  return private.start_authoritative_match(p_match_id,p_action_id,p_expected_version);
exception when serialization_failure then
  if sqlerrm <> 'stale_match_version' then raise; end if;
  perform private.raise_match_http_conflict();
end $$;

create or replace function public.apply_authoritative_command(p_match_id uuid,p_action_id uuid,p_expected_version integer,p_command jsonb)
returns jsonb language plpgsql volatile security definer set search_path='' as $$
begin
  return private.apply_authoritative_command(p_match_id,p_action_id,p_expected_version,p_command);
exception when serialization_failure then
  if sqlerrm <> 'stale_match_version' then raise; end if;
  perform private.raise_match_http_conflict();
end $$;

create or replace function public.quit_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language plpgsql volatile security definer set search_path='' as $$
begin
  return private.quit_authoritative_match(p_match_id,p_action_id,p_expected_version);
exception when serialization_failure then
  if sqlerrm <> 'stale_match_version' then raise; end if;
  perform private.raise_match_http_conflict();
end $$;

create or replace function public.cancel_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language plpgsql volatile security definer set search_path='' as $$
begin
  return private.cancel_authoritative_match(p_match_id,p_action_id,p_expected_version);
exception when serialization_failure then
  if sqlerrm <> 'stale_match_version' then raise; end if;
  perform private.raise_match_http_conflict();
end $$;
commit;
