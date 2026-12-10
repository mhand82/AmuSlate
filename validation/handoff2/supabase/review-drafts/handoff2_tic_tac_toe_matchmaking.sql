-- Apply after the Tic-tac-toe rules overlay in a disposable database.
begin;

insert into public.games (id, title, category)
values ('tic-tac-toe', 'Tic-tac-toe', 'grid_strategy')
on conflict (id) do nothing;

create table private.tic_tac_toe_queue (
  player_id uuid primary key references public.profiles(id) on delete cascade,
  joined_at timestamptz not null,
  expires_at timestamptz not null,
  match_id uuid references public.matches(id) on delete cascade
);
alter table private.tic_tac_toe_queue enable row level security;
revoke all on private.tic_tac_toe_queue from public, anon, authenticated;
create index tic_tac_toe_queue_waiting
  on private.tic_tac_toe_queue (joined_at, player_id) where match_id is null;

-- Keep assignments after a player leaves the queue so the original creator
-- cannot add a third seat to a completed or abandoned matchmaking game.
create table private.tic_tac_toe_assignments (
  match_id uuid primary key references public.matches(id) on delete cascade
);
alter table private.tic_tac_toe_assignments enable row level security;
revoke all on private.tic_tac_toe_assignments from public, anon, authenticated;

create function private.tic_tac_toe_seats_locked(p_match_id uuid)
returns boolean language sql stable security definer set search_path = ''
as $$
  select exists (select 1 from private.tic_tac_toe_assignments where match_id = p_match_id)
$$;
revoke all on function private.tic_tac_toe_seats_locked(uuid) from public, anon;
grant execute on function private.tic_tac_toe_seats_locked(uuid) to authenticated;
create policy matchmaking_seats_locked on public.match_players
  as restrictive for insert to authenticated
  with check (not private.tic_tac_toe_seats_locked(match_id));

create function private.tic_tac_toe_matchmaking(p_cancel boolean)
returns jsonb
language plpgsql security definer set search_path = ''
as $$
declare
  player uuid := auth.uid();
  opponent uuid;
  assigned_match uuid;
  current_time_at_lock timestamptz;
begin
  if player is null or not exists (select 1 from public.profiles where id = player) then
    raise exception 'Player profile required' using errcode = '42501';
  end if;

  -- Serialize this small single-game queue through assignment and cancellation.
  perform pg_catalog.pg_advisory_xact_lock(667531, 2);
  current_time_at_lock := pg_catalog.clock_timestamp();

  select q.match_id into assigned_match
    from private.tic_tac_toe_queue q
    join public.matches m on m.id = q.match_id
   where q.player_id = player and m.status in ('pending', 'active');
  if assigned_match is not null then
    return pg_catalog.jsonb_build_object('status', 'matched', 'match_id', assigned_match);
  end if;

  delete from private.tic_tac_toe_queue
   where (match_id is null and expires_at <= current_time_at_lock)
      or (player_id = player and match_id is not null);
  if p_cancel is true then
    delete from private.tic_tac_toe_queue where player_id = player;
    return '{"status":"cancelled"}'::jsonb;
  end if;

  select player_id into opponent
    from private.tic_tac_toe_queue
   where player_id <> player and match_id is null and expires_at > current_time_at_lock
   order by joined_at, player_id limit 1;

  insert into private.tic_tac_toe_queue (player_id, joined_at, expires_at)
  values (player, current_time_at_lock, current_time_at_lock + interval '2 minutes')
  on conflict (player_id) do update set expires_at = excluded.expires_at;
  if opponent is null then
    return '{"status":"waiting"}'::jsonb;
  end if;

  insert into public.matches (game_id, creator_id, status, public_state)
  values ('tic-tac-toe', opponent, 'active', '{"board":"---------"}')
  returning id into assigned_match;
  insert into public.match_players (match_id, seat_index, user_id, status)
  values (assigned_match, 0, opponent, 'active'), (assigned_match, 1, player, 'active');
  insert into private.tic_tac_toe_assignments (match_id) values (assigned_match);
  update private.tic_tac_toe_queue set match_id = assigned_match
   where player_id in (opponent, player);
  return pg_catalog.jsonb_build_object('status', 'matched', 'match_id', assigned_match);
end;
$$;

create function public.tic_tac_toe_matchmaking(p_cancel boolean default false)
returns jsonb language sql security invoker set search_path = ''
as $$ select private.tic_tac_toe_matchmaking(p_cancel) $$;

revoke all on function private.tic_tac_toe_matchmaking(boolean) from public, anon;
revoke all on function public.tic_tac_toe_matchmaking(boolean) from public, anon;
grant execute on function private.tic_tac_toe_matchmaking(boolean) to authenticated;
grant execute on function public.tic_tac_toe_matchmaking(boolean) to authenticated;

commit;
