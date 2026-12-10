-- NONDEPLOYABLE DEVELOPMENT DRAFT. Isolated CI only.
begin;

create table private.authoritative_ai_jobs (
  match_id uuid primary key references public.matches(id) on delete cascade,
  expected_version integer not null check (expected_version >= 3),
  queued_at timestamptz not null default clock_timestamp()
);
create index authoritative_ai_jobs_order on private.authoritative_ai_jobs(queued_at, match_id);

create table private.authoritative_ai_receipts (
  match_id uuid not null references public.matches(id) on delete cascade,
  expected_version integer not null check (expected_version >= 3),
  acknowledgement jsonb not null,
  primary key (match_id, expected_version)
);
alter table private.authoritative_ai_jobs enable row level security;
alter table private.authoritative_ai_receipts enable row level security;

-- The departure ledger pins the policy independently of the engine rules.
create view private.authoritative_ai_turns with (security_invoker=true) as
select m.id as match_id, m.version, p.seat_index, d.ai_policy_version
from public.matches m
join public.match_players p on p.match_id=m.id and p.seat_index=m.active_seat
join private.authoritative_departures d on d.match_id=m.id and d.seat_index=p.seat_index
where m.status='active' and m.engine_id='connect_four' and m.rules_version=1
  and p.status='active' and p.is_ai and p.user_id is null and p.ai_tier='intermediate'
  and not d.last_human and d.ai_policy_version=1 and d.result_version<=m.version
  and exists (
    select 1 from public.match_players h
    where h.match_id=m.id and h.status='active' and not h.is_ai and h.user_id is not null
  );

revoke all on private.authoritative_ai_jobs,private.authoritative_ai_receipts,
  private.authoritative_ai_turns from public,anon,authenticated,service_role;

create function private.schedule_authoritative_ai_turn()
returns trigger language plpgsql security invoker set search_path='' as $schedule$
begin
  if new.engine_id is null or new.version is not distinct from old.version then return null; end if;
  delete from private.authoritative_ai_jobs where match_id=new.id;
  insert into private.authoritative_ai_jobs(match_id,expected_version)
    select match_id,version from private.authoritative_ai_turns where match_id=new.id;
  return null;
end $schedule$;

create trigger schedule_authoritative_ai_turn after update on public.matches
for each row execute function private.schedule_authoritative_ai_turn();

-- Backfill already-substituted matches in the same transaction as trigger installation.
insert into private.authoritative_ai_jobs(match_id,expected_version)
  select match_id,version from private.authoritative_ai_turns;

create function private.execute_authoritative_ai_turn(p_match_id uuid,p_expected_version integer)
returns jsonb language plpgsql security invoker set search_path='' as $execute$
declare
  m public.matches%rowtype;
  turn private.authoritative_ai_turns%rowtype;
  command jsonb;
  state jsonb;
  ack jsonb;
begin
  if p_match_id is null or p_expected_version is null or p_expected_version<3 then
    raise exception 'invalid_ai_turn_request' using errcode='22023';
  end if;
  select * into m from public.matches where id=p_match_id for update;
  if not found then return null; end if;

  select acknowledgement into ack from private.authoritative_ai_receipts
    where match_id=p_match_id and expected_version=p_expected_version;
  if found then return ack; end if;
  if m.version<>p_expected_version or not exists (
    select 1 from private.authoritative_ai_jobs
    where match_id=p_match_id and expected_version=p_expected_version
  ) then return null; end if;

  select * into turn from private.authoritative_ai_turns
    where match_id=p_match_id and version=p_expected_version;
  if not found then return null; end if;

  command:=private.connect_four_v1_ai_command(m.public_state,turn.seat_index);
  state:=private.connect_four_v1_apply(m.public_state,turn.seat_index,command);
  update public.matches set public_state=state,active_seat=(state->>'next_seat')::integer,
    status=case when state->>'outcome'='playing' then 'active' else 'completed' end,
    version=version+1,updated_at=now() where id=p_match_id returning * into m;

  ack:=jsonb_build_object('match_id',m.id,'expected_version',p_expected_version,
    'version',m.version,'status',m.status,'active_seat',m.active_seat,'engine_id',m.engine_id,
    'rules_version',m.rules_version,'seat_index',turn.seat_index,
    'ai_policy_version',turn.ai_policy_version,'command',command,'updated_at',m.updated_at);
  insert into private.authoritative_ai_receipts(match_id,expected_version,acknowledgement)
    values (p_match_id,p_expected_version,ack);
  return ack;
end $execute$;

-- Poll one turn per transaction. Every path takes the match lock before
-- touching queue rows. An interrupted transaction leaves the job available.
create function private.process_next_authoritative_ai_turn()
returns jsonb language plpgsql security invoker set search_path='' as $worker$
declare
  job private.authoritative_ai_jobs%rowtype;
begin
  select j.* into job from private.authoritative_ai_jobs j
    join public.matches m on m.id=j.match_id and m.version=j.expected_version
    order by j.queued_at,j.match_id limit 1 for update of m skip locked;
  if not found then return null; end if;
  return private.execute_authoritative_ai_turn(job.match_id,job.expected_version);
end $worker$;

revoke all on function private.schedule_authoritative_ai_turn(),
  private.execute_authoritative_ai_turn(uuid,integer),
  private.process_next_authoritative_ai_turn() from public,anon,authenticated,service_role;
commit;
