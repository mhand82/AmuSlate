-- NONDEPLOYABLE DEVELOPMENT DRAFT. Owner-only transactions, no public RPC.
begin;
create table private.authoritative_action_receipts (
  match_id uuid not null references public.matches(id) on delete cascade,
  actor_id uuid not null references public.profiles(id) on delete cascade,
  action_id uuid not null,
  request_payload jsonb not null,
  acknowledgement jsonb not null,
  created_at timestamptz not null default now(),
  primary key(match_id,actor_id,action_id)
);
alter table private.authoritative_action_receipts enable row level security;
revoke all on private.authoritative_action_receipts from public,anon,authenticated,service_role;

create function private.start_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language plpgsql security invoker set search_path='' as $start$
declare
  actor uuid := auth.uid();
  m public.matches%rowtype;
  req jsonb;
  receipt private.authoritative_action_receipts%rowtype;
  ack jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null or p_action_id is null or p_expected_version is null or p_expected_version<1 then
    raise exception 'invalid_start_request' using errcode='22023';
  end if;
  lock table public.game_restrictions,public.group_members in share mode;
  select * into m from public.matches where id=p_match_id for update;
  if not found or m.creator_id is distinct from actor or not exists(
    select 1 from public.match_players where match_id=p_match_id and seat_index=0
      and user_id=actor and status='active' and not is_ai
  ) then raise exception 'match_access_denied' using errcode='42501'; end if;
  req:=jsonb_build_object('kind','start','expected_version',p_expected_version);
  select * into receipt from private.authoritative_action_receipts
    where match_id=p_match_id and actor_id=actor and action_id=p_action_id;
  if found then
    if receipt.request_payload is distinct from req then raise exception 'action_id_payload_mismatch' using errcode='22023'; end if;
    return receipt.acknowledgement;
  end if;
  perform private.require_match_start_admission(p_match_id,p_expected_version);
  if m.game_id<>'connect_four' or (select count(*) from public.match_players where match_id=p_match_id)<>2 then
    raise exception 'unsupported_engine_roster' using errcode='55000';
  end if;
  update public.matches set engine_id='connect_four',rules_version=1,status='active',
    public_state=private.connect_four_v1_replay('[]'),active_seat=0,version=version+1,updated_at=now()
    where id=p_match_id returning * into m;
  ack:=jsonb_build_object('match_id',m.id,'action_id',p_action_id,'version',m.version,
    'status',m.status,'active_seat',m.active_seat,'engine_id',m.engine_id,'rules_version',m.rules_version,'updated_at',m.updated_at);
  insert into private.authoritative_action_receipts(match_id,actor_id,action_id,request_payload,acknowledgement)
    values(p_match_id,actor,p_action_id,req,ack);
  return ack;
end $start$;

create function private.apply_authoritative_command(p_match_id uuid,p_action_id uuid,p_expected_version integer,p_command jsonb)
returns jsonb language plpgsql security invoker set search_path='' as $move$
declare
  actor uuid := auth.uid();
  m public.matches%rowtype;
  seat integer;
  req jsonb;
  receipt private.authoritative_action_receipts%rowtype;
  ack jsonb;
  state jsonb;
  col jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null or p_action_id is null or p_expected_version is null or p_expected_version<1
     or p_command is null or jsonb_typeof(p_command)<>'object' then
    raise exception 'invalid_command_request' using errcode='22023';
  end if;
  col:=p_command->'column';
  if col is null or p_command is distinct from jsonb_build_object('column',col)
     or jsonb_typeof(col)<>'number' or col::text !~ '^[0-6]$' then
    raise exception 'invalid_command' using errcode='22023';
  end if;
  select * into m from public.matches where id=p_match_id for update;
  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  select seat_index into seat from public.match_players where match_id=p_match_id
    and user_id=actor and status='active' and not is_ai;
  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  if m.engine_id is distinct from 'connect_four' or m.rules_version is distinct from 1 then
    raise exception 'unsupported_engine' using errcode='55000';
  end if;
  req:=jsonb_build_object('kind','command','expected_version',p_expected_version,'command',p_command);
  select * into receipt from private.authoritative_action_receipts
    where match_id=p_match_id and actor_id=actor and action_id=p_action_id;
  if found then
    if receipt.request_payload is distinct from req then raise exception 'action_id_payload_mismatch' using errcode='22023'; end if;
    return receipt.acknowledgement;
  end if;
  if m.status<>'active' then raise exception 'match_not_active' using errcode='55000'; end if;
  if m.version<>p_expected_version then raise exception 'stale_match_version' using errcode='40001'; end if;
  if seat is distinct from m.active_seat then raise exception 'not_your_turn' using errcode='42501'; end if;
  state:=private.connect_four_v1_apply(m.public_state,seat,p_command);
  update public.matches set public_state=state,active_seat=(state->>'next_seat')::integer,
    status=case when state->>'outcome'='playing' then 'active' else 'completed' end,
    version=version+1,updated_at=now() where id=p_match_id returning * into m;
  ack:=jsonb_build_object('match_id',m.id,'action_id',p_action_id,'version',m.version,
    'status',m.status,'active_seat',m.active_seat,'engine_id',m.engine_id,'rules_version',m.rules_version,'updated_at',m.updated_at);
  insert into private.authoritative_action_receipts(match_id,actor_id,action_id,request_payload,acknowledgement)
    values(p_match_id,actor,p_action_id,req,ack);
  return ack;
end $move$;
revoke all on function private.start_authoritative_match(uuid,uuid,integer),
  private.apply_authoritative_command(uuid,uuid,integer,jsonb) from public,anon,authenticated,service_role;
commit;
