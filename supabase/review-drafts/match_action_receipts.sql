-- Review draft: apply after existing migrations and authorization draft in isolated test database only.
-- Full request retained for exact JSONB comparison; retention and privacy review required.
create table private.match_action_receipts (
 match_id uuid not null references public.matches(id) on delete cascade,
 actor_id uuid not null references public.profiles(id) on delete cascade,
 action_id uuid not null,
 request_payload jsonb not null,
 acknowledgement jsonb not null,
 created_at timestamptz not null default now(),
 primary key (match_id, actor_id, action_id)
);
alter table private.match_action_receipts enable row level security;
revoke all on private.match_action_receipts from public, anon, authenticated;
create or replace function public.submit_move_idempotent(
  p_match_id uuid,
  p_action_id uuid,
  p_expected_version integer,
  p_public_state jsonb,
  p_next_active_seat integer,
  p_private_state jsonb default null
)
returns jsonb
language plpgsql
security definer
set search_path = ''
as $$
declare
  v_match public.matches%rowtype;
  v_player public.match_players%rowtype;
  v_request jsonb;
  v_receipt private.match_action_receipts%rowtype;
  v_ack jsonb;
begin
  if auth.uid() is null then raise exception 'authentication_required' using errcode = '28000'; end if;
  if p_action_id is null then raise exception 'action_id_required' using errcode = '22023'; end if;
  if p_private_state is not null and (jsonb_typeof(p_private_state) <> 'object' or pg_column_size(p_private_state) > 8192) then raise exception 'invalid_private_state' using errcode = '22023'; end if;
  if p_expected_version is null then raise exception 'expected_version_required' using errcode = '22023'; end if;
  if p_public_state is null or jsonb_typeof(p_public_state) <> 'object'
     or pg_column_size(p_public_state) > 16384 then
    raise exception 'invalid_public_state' using errcode = '22023';
  end if;

  select * into v_match from public.matches where id = p_match_id for update;
  if not found then raise exception 'match_access_denied' using errcode = '42501'; end if;
  if not exists (select 1 from public.match_players where match_id = p_match_id and user_id = auth.uid() and status = 'active') then
    raise exception 'match_access_denied' using errcode = '42501';
  end if;
  v_request := jsonb_build_object('expected_version', p_expected_version, 'public_state', p_public_state, 'next_active_seat', p_next_active_seat, 'private_state', p_private_state);
  select * into v_receipt from private.match_action_receipts
    where match_id = p_match_id and actor_id = auth.uid() and action_id = p_action_id;
  if found then
    if v_receipt.request_payload is distinct from v_request then
      raise exception 'action_id_payload_mismatch' using errcode = '22023';
    end if;
    return v_receipt.acknowledgement;
  end if;
  if v_match.status <> 'active' then raise exception 'match_not_active' using errcode = '55000'; end if;
  if v_match.version <> p_expected_version then
    raise exception 'stale_match_version' using errcode = '40001',
      detail = jsonb_build_object('expected', p_expected_version, 'current', v_match.version)::text;
  end if;

  select * into v_player
    from public.match_players
   where match_id = p_match_id and seat_index = v_match.active_seat
     and user_id = auth.uid() and status = 'active'
   for update;
  if not found then raise exception 'not_your_turn' using errcode = '42501'; end if;

  if not exists (
    select 1 from public.match_players
     where match_id = p_match_id and seat_index = p_next_active_seat
       and status = 'active'
  ) then raise exception 'invalid_next_seat' using errcode = '22023'; end if;

  update public.matches
     set public_state = p_public_state,
         active_seat = p_next_active_seat,
         version = version + 1,
         updated_at = now()
   where id = p_match_id
   returning * into v_match;

  if p_private_state is not null then
    if jsonb_typeof(p_private_state) <> 'object' or pg_column_size(p_private_state) > 8192 then
      raise exception 'invalid_private_state' using errcode = '22023';
    end if;
    insert into public.match_private_states(match_id, user_id, private_state, updated_at)
    values (p_match_id, auth.uid(), p_private_state, now())
    on conflict (match_id, user_id)
    do update set private_state = excluded.private_state, updated_at = now();
  end if;

  v_ack := jsonb_build_object('match_id', v_match.id, 'action_id', p_action_id, 'version', v_match.version,
    'active_seat', v_match.active_seat, 'updated_at', v_match.updated_at);
  insert into private.match_action_receipts(match_id, actor_id, action_id, request_payload, acknowledgement)
    values (p_match_id, auth.uid(), p_action_id, v_request, v_ack);
  return v_ack;
end;
$$;


revoke all on function public.submit_move_idempotent(uuid,uuid,integer,jsonb,integer,jsonb) from public, anon;
grant execute on function public.submit_move_idempotent(uuid,uuid,integer,jsonb,integer,jsonb) to authenticated;
-- Legacy submit_move remains available until client migration; must be retired before enforcing universal idempotency.
