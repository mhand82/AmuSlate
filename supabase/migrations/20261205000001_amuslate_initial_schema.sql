-- Amuslate Initial Schema, Helper Functions, RLS Policies & Indexes
-- Apply once to a new Supabase project. Keep this file as the canonical migration.
-- Security hardening: pin_hash is never selectable through the client Data API;
-- private helper functions are executable only by authenticated users.

create extension if not exists pgcrypto;

create schema if not exists private;

-- =====================================================================
-- 1. ACCOUNTS, GROUPS & GAME RESTRICTIONS
-- =====================================================================

create table if not exists public.profiles (
  id uuid primary key references auth.users(id) on delete cascade,
  display_name text unique not null,
  role text not null default 'user' check (role in ('user', 'admin')),
  stay_logged_in_default boolean not null default false,
  pin_hash text,
  created_at timestamptz not null default now()
);

create table if not exists public.groups (
  id uuid primary key default gen_random_uuid(),
  name text not null,
  description text,
  created_by uuid references public.profiles(id) on delete set null,
  created_at timestamptz not null default now()
);

create table if not exists public.group_members (
  group_id uuid not null references public.groups(id) on delete cascade,
  user_id uuid not null references public.profiles(id) on delete cascade,
  added_by uuid references public.profiles(id) on delete set null,
  created_at timestamptz not null default now(),
  primary key (group_id, user_id)
);

create table if not exists public.games (
  id text primary key,
  title text not null,
  category text not null check (
    category in (
      'grid_strategy',
      'card_tile',
      'track_dice_story',
      'deduction_tabletop',
      'casual_puzzles'
    )
  ),
  supported_modes text[] not null default array['single_screen']::text[],
  min_players int not null default 1 check (min_players >= 1),
  max_players int not null default 2 check (max_players >= min_players),
  is_active boolean not null default true
);

create table if not exists public.game_restrictions (
  id uuid primary key default gen_random_uuid(),
  game_id text not null references public.games(id) on delete cascade,
  target_user_id uuid references public.profiles(id) on delete cascade,
  target_group_id uuid references public.groups(id) on delete cascade,
  reason text,
  created_by uuid references public.profiles(id) on delete set null,
  created_at timestamptz not null default now(),
  constraint game_restrictions_single_target_chk check (
    num_nonnulls(target_user_id, target_group_id) = 1
  )
);

-- =====================================================================
-- 2. CONCURRENT MATCHES, HIDDEN HANDS & MESSAGES
-- =====================================================================

create table if not exists public.matches (
  id uuid primary key default gen_random_uuid(),
  game_id text not null references public.games(id),
  creator_id uuid not null references public.profiles(id),
  status text not null default 'pending' check (
    status in ('pending', 'active', 'completed', 'cancelled')
  ),
  active_seat int not null default 0,
  version int not null default 1 check (version >= 1),
  public_state jsonb not null default '{}'::jsonb,
  created_at timestamptz not null default now(),
  updated_at timestamptz not null default now()
);

create table if not exists public.match_players (
  match_id uuid not null references public.matches(id) on delete cascade,
  seat_index int not null check (seat_index >= 0),
  user_id uuid references public.profiles(id) on delete set null,
  is_ai boolean not null default false,
  ai_tier text check (ai_tier in ('beginner', 'intermediate', 'pro')),
  status text not null default 'invited' check (
    status in ('invited', 'active', 'quit_replaced_by_ai')
  ),
  primary key (match_id, seat_index),
  constraint match_players_ai_or_user_chk check (
    (is_ai = true and ai_tier is not null) or
    (is_ai = false and user_id is not null)
  )
);

create table if not exists public.match_private_states (
  match_id uuid not null references public.matches(id) on delete cascade,
  user_id uuid not null references public.profiles(id) on delete cascade,
  private_state jsonb not null default '{}'::jsonb,
  updated_at timestamptz not null default now(),
  primary key (match_id, user_id)
);

create table if not exists public.match_messages (
  id uuid primary key default gen_random_uuid(),
  match_id uuid not null references public.matches(id) on delete cascade,
  sender_id uuid not null references public.profiles(id) on delete cascade,
  quick_reply_code text check (
    quick_reply_code in ('good_move', 'congrats', 'thoughts')
  ),
  body text check (body is null or char_length(body) <= 240),
  created_at timestamptz not null default now(),
  constraint match_messages_content_chk check (
    quick_reply_code is not null or (body is not null and btrim(body) <> '')
  )
);

-- =====================================================================
-- 3. DEVICES & STEALTH LOST-DEVICE CHECK-INS
-- =====================================================================

create table if not exists public.devices (
  id uuid primary key default gen_random_uuid(),
  hardware_uid text unique not null,
  friendly_name text not null,
  location_tracking_enabled boolean not null default false,
  is_lost boolean not null default false,
  request_location_next_wake boolean not null default false,
  last_resolved_zone text,
  last_seen_at timestamptz,
  created_at timestamptz not null default now()
);

create table if not exists public.device_checkins (
  id uuid primary key default gen_random_uuid(),
  device_id uuid not null references public.devices(id) on delete cascade,
  battery_pct int check (battery_pct between 0 and 100),
  wifi_aps jsonb not null default '[]'::jsonb,
  nearby_units jsonb,
  resolved_location jsonb,
  location_changed boolean not null default false,
  checked_in_at timestamptz not null default now()
);

-- =====================================================================
-- 4. HELPER FUNCTIONS (PRIVATE SCHEMA)
-- =====================================================================

create or replace function private.is_admin()
returns boolean
language sql
security definer
set search_path = ''
as $$
  select exists (
    select 1
    from public.profiles
    where id = (select auth.uid())
      and role = 'admin'
  );
$$;

create or replace function private.is_match_participant(p_match_id uuid)
returns boolean
language sql
security definer
set search_path = ''
as $$
  select exists (
    select 1
    from public.match_players
    where match_id = p_match_id
      and user_id = (select auth.uid())
      and status in ('invited', 'active')
  );
$$;

-- The functions are SECURITY DEFINER to safely inspect protected rows.
-- Lock down the private schema and function execution explicitly.
revoke all on schema private from public, anon, authenticated;
grant usage on schema private to authenticated;
revoke all on function private.is_admin() from public, anon;
revoke all on function private.is_match_participant(uuid) from public, anon;
grant execute on function private.is_admin() to authenticated;
grant execute on function private.is_match_participant(uuid) to authenticated;

-- =====================================================================
-- 5. INDEXES FOR FAST WAKE-SYNC & RLS QUERIES
-- =====================================================================

create index if not exists idx_profiles_role on public.profiles(role);
create index if not exists idx_group_members_user_id on public.group_members(user_id);
create index if not exists idx_game_restrictions_target_user on public.game_restrictions(target_user_id);
create index if not exists idx_game_restrictions_target_group on public.game_restrictions(target_group_id);
create index if not exists idx_match_players_user_status on public.match_players(user_id, status);
create index if not exists idx_match_private_states_match_user on public.match_private_states(match_id, user_id);
create index if not exists idx_match_messages_match_created on public.match_messages(match_id, created_at desc);
create index if not exists idx_device_checkins_device_time on public.device_checkins(device_id, checked_in_at desc);

-- =====================================================================
-- 6. ROW-LEVEL SECURITY & PRIVILEGES
-- =====================================================================

alter table public.profiles enable row level security;
alter table public.groups enable row level security;
alter table public.group_members enable row level security;
alter table public.games enable row level security;
alter table public.game_restrictions enable row level security;
alter table public.matches enable row level security;
alter table public.match_players enable row level security;
alter table public.match_private_states enable row level security;
alter table public.match_messages enable row level security;
alter table public.devices enable row level security;
alter table public.device_checkins enable row level security;

revoke all on all tables in schema public from anon, authenticated;

-- Profiles: expose safe profile columns only; pin_hash must never be client-readable.
grant insert (id, display_name, stay_logged_in_default)
  on public.profiles to authenticated;
grant update (display_name, stay_logged_in_default)
  on public.profiles to authenticated;
grant select (id, display_name, role, stay_logged_in_default, created_at)
  on public.profiles to authenticated;
revoke update (role) on public.profiles from authenticated;

create policy profiles_select_policy on public.profiles
  for select to authenticated
  using (true);

create policy profiles_insert_self_policy on public.profiles
  for insert to authenticated
  with check (id = (select auth.uid()) and role = 'user');

create policy profiles_update_self_policy on public.profiles
  for update to authenticated
  using (id = (select auth.uid()) or (select private.is_admin()))
  with check (id = (select auth.uid()) or (select private.is_admin()));

-- Groups & Group Members
grant select on public.groups, public.group_members to authenticated;
grant insert, update, delete on public.groups, public.group_members to authenticated;

create policy groups_select_policy on public.groups
  for select to authenticated
  using (
    (select private.is_admin())
    or exists (
      select 1 from public.group_members gm
      where gm.group_id = id and gm.user_id = (select auth.uid())
    )
  );

create policy groups_admin_write_policy on public.groups
  for all to authenticated
  using ((select private.is_admin()))
  with check ((select private.is_admin()));

create policy group_members_select_policy on public.group_members
  for select to authenticated
  using ((select private.is_admin()) or user_id = (select auth.uid()));

create policy group_members_admin_write_policy on public.group_members
  for all to authenticated
  using ((select private.is_admin()))
  with check ((select private.is_admin()));

-- Games & Game Restrictions
grant select on public.games, public.game_restrictions to authenticated;
grant insert, update, delete on public.games, public.game_restrictions to authenticated;

create policy games_select_policy on public.games
  for select to authenticated
  using (is_active = true or (select private.is_admin()));

create policy games_admin_write_policy on public.games
  for all to authenticated
  using ((select private.is_admin()))
  with check ((select private.is_admin()));

create policy game_restrictions_select_policy on public.game_restrictions
  for select to authenticated
  using (
    (select private.is_admin())
    or target_user_id = (select auth.uid())
    or exists (
      select 1 from public.group_members gm
      where gm.group_id = target_group_id and gm.user_id = (select auth.uid())
    )
  );

create policy game_restrictions_admin_write_policy on public.game_restrictions
  for all to authenticated
  using ((select private.is_admin()))
  with check ((select private.is_admin()));

-- Matches & Match Players
grant select, insert, update on public.matches, public.match_players to authenticated;

create policy matches_select_policy on public.matches
  for select to authenticated
  using ((select private.is_admin()) or (select private.is_match_participant(id)));

create policy matches_insert_policy on public.matches
  for insert to authenticated
  with check (creator_id = (select auth.uid()));

create policy matches_update_policy on public.matches
  for update to authenticated
  using ((select private.is_admin()) or (select private.is_match_participant(id)))
  with check ((select private.is_admin()) or (select private.is_match_participant(id)));

create policy match_players_select_policy on public.match_players
  for select to authenticated
  using ((select private.is_admin()) or (select private.is_match_participant(match_id)));

create policy match_players_insert_policy on public.match_players
  for insert to authenticated
  with check (
    (select private.is_admin())
    or exists (
      select 1 from public.matches m
      where m.id = match_id and m.creator_id = (select auth.uid())
    )
  );

create policy match_players_update_policy on public.match_players
  for update to authenticated
  using ((select private.is_admin()) or user_id = (select auth.uid()))
  with check ((select private.is_admin()) or user_id = (select auth.uid()));

-- Match Private States (strictly own row only)
grant select on public.match_private_states to authenticated;

create policy match_private_states_select_own on public.match_private_states
  for select to authenticated
  using (user_id = (select auth.uid()));

-- Match Messages
grant select, insert on public.match_messages to authenticated;

create policy match_messages_select_policy on public.match_messages
  for select to authenticated
  using ((select private.is_admin()) or (select private.is_match_participant(match_id)));

create policy match_messages_insert_policy on public.match_messages
  for insert to authenticated
  with check (
    sender_id = (select auth.uid())
    and (select private.is_match_participant(match_id))
  );

-- Devices & Device Check-Ins (Admin-only visibility for stealth tracking)
grant select, insert, update on public.devices to authenticated;
grant select on public.device_checkins to authenticated;

create policy devices_admin_policy on public.devices
  for all to authenticated
  using ((select private.is_admin()))
  with check ((select private.is_admin()));

create policy device_checkins_admin_select_policy on public.device_checkins
  for select to authenticated
  using ((select private.is_admin()));

-- End of Amuslate initial schema.
