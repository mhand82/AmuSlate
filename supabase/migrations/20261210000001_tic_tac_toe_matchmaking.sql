begin;

create schema amuslate_ttt;
revoke all on schema amuslate_ttt from public, anon, authenticated;
grant usage on schema amuslate_ttt to authenticated;

create table amuslate_ttt.matches (
  id uuid primary key default gen_random_uuid(),
  player_x uuid not null references auth.users(id) on delete cascade,
  player_o uuid not null references auth.users(id) on delete cascade,
  board text not null default '---------' check (board ~ '^[XO-]{9}$'),
  version integer not null default 1 check (version between 1 and 10),
  active_seat integer not null default 0 check (active_seat in (0, 1)),
  completed boolean not null default false,
  check (player_x <> player_o)
);
create index on amuslate_ttt.matches(player_x);
create index on amuslate_ttt.matches(player_o);

create table amuslate_ttt.queue (
  player uuid primary key references auth.users(id) on delete cascade,
  joined_at timestamptz not null,
  expires_at timestamptz not null,
  match_id uuid references amuslate_ttt.matches(id) on delete cascade
);
create index on amuslate_ttt.queue(joined_at, player) where match_id is null;
create index on amuslate_ttt.queue(match_id);

create table amuslate_ttt.receipts (
  match_id uuid not null references amuslate_ttt.matches(id) on delete cascade,
  player uuid not null,
  action_id uuid not null,
  request jsonb not null,
  receipt jsonb not null,
  primary key (match_id, player, action_id)
);

alter table amuslate_ttt.matches enable row level security;
alter table amuslate_ttt.queue enable row level security;
alter table amuslate_ttt.receipts enable row level security;
revoke all on all tables in schema amuslate_ttt from public, anon, authenticated;

create or replace function amuslate_ttt.tic_tac_toe_outcome(board text)
returns text
language plpgsql immutable strict security invoker set search_path = ''
as $$
declare
  line integer[];
  mark text;
begin
  foreach line slice 1 in array array[
    [1,2,3],[4,5,6],[7,8,9],[1,4,7],[2,5,8],[3,6,9],[1,5,9],[3,5,7]
  ] loop
    mark := substr(board, line[1], 1);
    if mark in ('X', 'O') and mark = substr(board, line[2], 1)
                          and mark = substr(board, line[3], 1) then
      return mark;
    end if;
  end loop;
  if strpos(board, '-') = 0 then return 'draw'; end if;
  return null;
end;
$$;
revoke all on function amuslate_ttt.tic_tac_toe_outcome(text) from public, anon, authenticated;

create or replace function amuslate_ttt.assert_tic_tac_toe_move(
  previous_state jsonb, next_state jsonb, current_version integer,
  current_seat integer, next_seat integer
) returns void
language plpgsql immutable security invoker set search_path = ''
as $$
declare
  previous_board text;
  next_board text := next_state ->> 'board';
  mark text;
  x_count integer;
  o_count integer;
  index integer;
  changed integer := 0;
begin
  if previous_state = '{}'::jsonb and current_version = 1 then
    previous_board := '---------';
  else
    previous_board := previous_state ->> 'board';
    if previous_board is null or previous_board !~ '^[XO-]{9}$'
       or previous_state is distinct from jsonb_build_object('board', previous_board) then
      raise exception 'invalid_stored_tic_tac_toe_board' using errcode = '22023';
    end if;
  end if;
  if next_board is null or next_board !~ '^[XO-]{9}$'
     or next_state is distinct from jsonb_build_object('board', next_board) then
    raise exception 'invalid_tic_tac_toe_board' using errcode = '22023';
  end if;

  x_count := length(previous_board) - length(replace(previous_board, 'X', ''));
  o_count := length(previous_board) - length(replace(previous_board, 'O', ''));
  if current_version is distinct from x_count + o_count + 1
     or (x_count <> o_count and x_count <> o_count + 1)
     or current_seat is distinct from x_count - o_count
     or next_seat is distinct from 1 - current_seat then
    raise exception 'invalid_tic_tac_toe_turn' using errcode = '22023';
  end if;
  if amuslate_ttt.tic_tac_toe_outcome(previous_board) is not null then
    raise exception 'tic_tac_toe_match_complete' using errcode = '22023';
  end if;
  mark := case current_seat when 0 then 'X' else 'O' end;
  for index in 1..9 loop
    if substr(previous_board, index, 1) <> substr(next_board, index, 1) then
      if substr(previous_board, index, 1) <> '-' or substr(next_board, index, 1) <> mark then
        raise exception 'invalid_tic_tac_toe_move' using errcode = '22023';
      end if;
      changed := changed + 1;
    end if;
  end loop;
  if changed <> 1 then
    raise exception 'tic_tac_toe_move_must_fill_one_square' using errcode = '22023';
  end if;
end;
$$;
revoke all on function amuslate_ttt.assert_tic_tac_toe_move(jsonb,jsonb,integer,integer,integer)
  from public, anon, authenticated;



create function amuslate_ttt.player_id()
returns uuid language plpgsql stable set search_path = ''
as $$
begin
  if auth.uid() is null or coalesce(auth.jwt()->>'is_anonymous', 'false') <> 'false' then
    raise exception 'player_session_required' using errcode = '42501';
  end if;
  return auth.uid();
end;
$$;

create function amuslate_ttt.matchmake(p_cancel boolean, p_new boolean)
returns jsonb language plpgsql security definer set search_path = ''
as $$
declare
  actor uuid := amuslate_ttt.player_id();
  opponent uuid;
  current_match amuslate_ttt.matches%rowtype;
  queue_time timestamptz;
begin
  perform pg_advisory_xact_lock(667531, 3);
  queue_time := clock_timestamp();

  select m.* into current_match
    from amuslate_ttt.queue q join amuslate_ttt.matches m on m.id = q.match_id
   where q.player = actor;
  if found then
    if p_new is not true or p_cancel is true or not current_match.completed then
      return jsonb_build_object('status', 'matched', 'match_id', current_match.id);
    end if;
    delete from amuslate_ttt.queue where player = actor;
  end if;

  delete from amuslate_ttt.queue where match_id is null and expires_at <= queue_time;
  if p_cancel is true then
    delete from amuslate_ttt.queue where player = actor;
    return '{"status":"cancelled"}'::jsonb;
  end if;

  select player into opponent from amuslate_ttt.queue
   where player <> actor and match_id is null order by joined_at, player limit 1;
  insert into amuslate_ttt.queue(player, joined_at, expires_at)
  values (actor, queue_time, queue_time + interval '2 minutes')
  on conflict (player) do update set expires_at = excluded.expires_at;
  if opponent is null then return '{"status":"waiting"}'::jsonb; end if;

  insert into amuslate_ttt.matches(player_x, player_o) values (opponent, actor)
  returning * into current_match;
  update amuslate_ttt.queue set match_id = current_match.id where player in (actor, opponent);
  return jsonb_build_object('status', 'matched', 'match_id', current_match.id);
end;
$$;

create function amuslate_ttt.read_board(p_match_id uuid)
returns jsonb language plpgsql stable security definer set search_path = ''
as $$
declare
  actor uuid := amuslate_ttt.player_id();
  current_match amuslate_ttt.matches%rowtype;
begin
  select * into current_match from amuslate_ttt.matches
   where id = p_match_id and actor in (player_x, player_o);
  if not found then raise exception 'match_access_denied' using errcode = '42501'; end if;
  return jsonb_build_object('match_id', p_match_id, 'board', current_match.board,
    'version', current_match.version, 'active_seat', current_match.active_seat,
    'seat', case when actor = current_match.player_x then 0 else 1 end,
    'completed', current_match.completed);
end;
$$;

create function amuslate_ttt.play(
  p_match_id uuid, p_action_id uuid, p_expected_version integer,
  p_public_state jsonb, p_next_active_seat integer, p_private_state jsonb
) returns jsonb language plpgsql security definer set search_path = ''
as $$
declare
  actor uuid := amuslate_ttt.player_id();
  current_match amuslate_ttt.matches%rowtype;
  previous amuslate_ttt.receipts%rowtype;
  move_request jsonb;
  acknowledgment jsonb;
begin
  if p_action_id is null or p_expected_version is null or p_private_state is not null
     or p_public_state is null or pg_column_size(p_public_state) > 128 then
    raise exception 'invalid_tic_tac_toe_request' using errcode = '22023';
  end if;
  select * into current_match from amuslate_ttt.matches
   where id = p_match_id and actor in (player_x, player_o) for update;
  if not found then raise exception 'match_access_denied' using errcode = '42501'; end if;
  move_request := jsonb_build_array(p_expected_version, p_public_state, p_next_active_seat);
  select * into previous from amuslate_ttt.receipts
   where match_id = p_match_id and player = actor and action_id = p_action_id;
  if found then
    if previous.request is distinct from move_request then
      raise exception 'action_id_payload_mismatch' using errcode = '22023';
    end if;
    return previous.receipt;
  end if;
  if current_match.completed then raise exception 'match_complete' using errcode = '22023'; end if;
  if current_match.version <> p_expected_version then
    raise exception 'stale_match_version' using errcode = '40001';
  end if;
  if actor <> (case when current_match.active_seat = 0 then current_match.player_x else current_match.player_o end) then
    raise exception 'not_your_turn' using errcode = '42501';
  end if;
  perform amuslate_ttt.assert_tic_tac_toe_move(jsonb_build_object('board', current_match.board),
    p_public_state, current_match.version, current_match.active_seat, p_next_active_seat);
  update amuslate_ttt.matches set board = p_public_state->>'board',
    version = version + 1, active_seat = p_next_active_seat,
    completed = amuslate_ttt.tic_tac_toe_outcome(p_public_state->>'board') is not null
   where id = p_match_id returning * into current_match;
  acknowledgment := jsonb_build_object('match_id', p_match_id, 'action_id', p_action_id,
    'version', current_match.version, 'active_seat', current_match.active_seat);
  insert into amuslate_ttt.receipts values (p_match_id, actor, p_action_id, move_request, acknowledgment);
  return acknowledgment;
end;
$$;

create function public.amuslate_ttt_matchmake(p_cancel boolean default false, p_new boolean default false)
returns jsonb language sql security invoker set search_path = ''
as $$ select amuslate_ttt.matchmake(p_cancel, p_new) $$;

create function public.amuslate_ttt_board(p_match_id uuid)
returns jsonb language sql stable security invoker set search_path = ''
as $$ select amuslate_ttt.read_board(p_match_id) $$;

create function public.amuslate_ttt_move(
  p_match_id uuid, p_action_id uuid, p_expected_version integer,
  p_public_state jsonb, p_next_active_seat integer, p_private_state jsonb default null
) returns jsonb language sql security invoker set search_path = ''
as $$ select amuslate_ttt.play(p_match_id, p_action_id, p_expected_version,
  p_public_state, p_next_active_seat, p_private_state) $$;

revoke all on all functions in schema amuslate_ttt from public, anon, authenticated;
grant execute on function amuslate_ttt.matchmake(boolean,boolean), amuslate_ttt.read_board(uuid),
  amuslate_ttt.play(uuid,uuid,integer,jsonb,integer,jsonb) to authenticated;
revoke all on function public.amuslate_ttt_matchmake(boolean,boolean), public.amuslate_ttt_board(uuid),
  public.amuslate_ttt_move(uuid,uuid,integer,jsonb,integer,jsonb) from public, anon, authenticated;
grant execute on function public.amuslate_ttt_matchmake(boolean,boolean), public.amuslate_ttt_board(uuid),
  public.amuslate_ttt_move(uuid,uuid,integer,jsonb,integer,jsonb) to authenticated;

commit;
