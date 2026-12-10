-- NONDEPLOYABLE DEVELOPMENT DRAFT. Account-scoped cloud checkpoints.
begin;

create table private.owner_cloud_checkpoints (
  owner_id uuid not null references public.profiles(id) on delete cascade,
  game_id text not null check (game_id ~ '^[a-z0-9_-]{1,35}$'),
  revision integer not null check (revision > 0),
  schema_version integer,
  state jsonb,
  last_action_id uuid not null,
  last_request_hash bytea not null check (octet_length(last_request_hash)=32),
  updated_at timestamptz not null,
  primary key (owner_id,game_id),
  check (
    (state is null and schema_version is null)
    or (state is not null and jsonb_typeof(state)='object'
      and octet_length(state::text)<=16384 and schema_version is not null
      and schema_version between 1 and 65535)
  )
);
alter table private.owner_cloud_checkpoints enable row level security;
revoke all on private.owner_cloud_checkpoints from public,anon,authenticated,service_role;

create function private.cloud_checkpoint_account()
returns uuid language plpgsql security invoker set search_path='' as $account$
declare owner uuid:=auth.uid();
begin
  if owner is null then raise exception 'authentication_required' using errcode='28000'; end if;
  perform private.require_live_account(owner);
  return owner;
end $account$;

create function public.get_my_cloud_checkpoint(p_game_id text)
returns jsonb language plpgsql security definer set search_path='' as $read$
declare owner uuid:=private.cloud_checkpoint_account();
        saved private.owner_cloud_checkpoints%rowtype;
begin
  if p_game_id is null or p_game_id !~ '^[a-z0-9_-]{1,35}$' then
    raise exception 'invalid_cloud_game' using errcode='22023';
  end if;
  select * into saved from private.owner_cloud_checkpoints where owner_id=owner and game_id=p_game_id;
  return jsonb_build_object('game_id',p_game_id,'revision',coalesce(saved.revision,0),
    'schema_version',saved.schema_version,'state',saved.state,'updated_at',saved.updated_at);
end $read$;

-- A null schema and state remove the payload but keep a revision tombstone.
-- Existing local data and authoritative match state are outside this API.
create function public.write_my_cloud_checkpoint(
  p_game_id text,p_action_id uuid,p_expected_revision integer,p_schema_version integer,p_state jsonb
)
returns jsonb language plpgsql security definer set search_path='' as $write$
declare owner uuid:=private.cloud_checkpoint_account();
        saved private.owner_cloud_checkpoints%rowtype;
        request_hash bytea;
begin
  if p_game_id is null or p_game_id !~ '^[a-z0-9_-]{1,35}$' or p_action_id is null
     or p_expected_revision is null or p_expected_revision < 0
     or ((p_state is null and p_schema_version is null)
       or (p_state is not null and jsonb_typeof(p_state)='object' and octet_length(p_state::text)<=16384
         and p_schema_version is not null and p_schema_version between 1 and 65535)) is not true then
    raise exception 'invalid_cloud_checkpoint' using errcode='22023';
  end if;
  request_hash:=sha256(convert_to(jsonb_build_array(p_expected_revision,p_schema_version,p_state)::text,'UTF8'));

  -- Serialize first writes as well as updates for the same account and game.
  -- The account lifecycle lock above remains held until the transaction ends.
  perform pg_advisory_xact_lock(hashtextextended('cloud-checkpoint:'||owner::text||':'||p_game_id,0));
  select * into saved from private.owner_cloud_checkpoints where owner_id=owner and game_id=p_game_id;
  if saved.last_action_id=p_action_id then
    if saved.last_request_hash<>request_hash then
      raise exception 'cloud_action_id_payload_mismatch' using errcode='22023';
    end if;
  else
    if coalesce(saved.revision,0)<>p_expected_revision then
      raise exception 'stale_cloud_revision' using errcode='PT409';
    end if;
    if p_expected_revision=2147483647 then
      raise exception 'cloud_revision_exhausted' using errcode='55000';
    end if;
    if p_state is not null and not exists(select 1 from public.games where id=p_game_id and is_active) then
      raise exception 'cloud_game_unavailable' using errcode='22023';
    end if;
    if p_state is null and saved.revision is null then
      -- No existing checkpoint, so removing it cannot accumulate empty rows.
      return jsonb_build_object('game_id',p_game_id,'action_id',p_action_id,'revision',0,'updated_at',null);
    end if;
    insert into private.owner_cloud_checkpoints(owner_id,game_id,revision,schema_version,state,
      last_action_id,last_request_hash,updated_at)
      values(owner,p_game_id,p_expected_revision+1,p_schema_version,p_state,p_action_id,request_hash,clock_timestamp())
      on conflict(owner_id,game_id) do update
      set revision=excluded.revision,schema_version=excluded.schema_version,state=excluded.state,
        last_action_id=excluded.last_action_id,last_request_hash=excluded.last_request_hash,updated_at=excluded.updated_at
      returning * into saved;
  end if;
  return jsonb_build_object('game_id',p_game_id,'action_id',p_action_id,
    'revision',saved.revision,'updated_at',saved.updated_at);
end $write$;

revoke all on function private.cloud_checkpoint_account(),
  public.get_my_cloud_checkpoint(text),public.write_my_cloud_checkpoint(text,uuid,integer,integer,jsonb)
  from public,anon,authenticated,service_role;
grant execute on function public.get_my_cloud_checkpoint(text),
  public.write_my_cloud_checkpoint(text,uuid,integer,integer,jsonb) to authenticated;

commit;
