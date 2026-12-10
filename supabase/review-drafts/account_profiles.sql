-- NONDEPLOYABLE DEVELOPMENT DRAFT. New account RPCs have no client grants.
begin;

-- Names compare case-insensitively across languages and canonical Unicode
-- forms, while accented and unaccented names remain distinct.
create collation private.caseless_display_name (
  provider=icu, locale='und-u-ks-level2', deterministic=false
);

create table private.account_details (
  account_id uuid primary key references public.profiles(id) on delete cascade,
  first_name text not null check (
    char_length(first_name) between 1 and 48 and first_name=btrim(first_name) and first_name !~ '[[:cntrl:]]'
  ),
  last_name text not null check (
    char_length(last_name) between 1 and 48 and last_name=btrim(last_name) and last_name !~ '[[:cntrl:]]'
  ),
  username text not null check (username collate pg_catalog."C" ~ '^[A-Za-z][A-Za-z0-9_]{2,23}$'),
  display_preference text not null default 'username' check (display_preference in ('username','first_name'))
);
create unique index account_details_username_unique on private.account_details(lower(username collate pg_catalog."C"));
alter table private.account_details enable row level security;
revoke all on private.account_details from public,anon,authenticated,service_role,amuslate_ai_worker;

-- A private display label in a legacy profile may itself be a real name.
-- Other clients find registered players via exact username lookup.
alter policy profiles_select_policy on public.profiles using (id=(select auth.uid()));
revoke insert (id,display_name,stay_logged_in_default), update (display_name)
  on public.profiles from public,anon,authenticated;

create function private.has_application_profile()
returns boolean language sql stable security definer set search_path='' as $profile$
  select exists(select 1 from public.profiles where id=(select auth.uid()))
$profile$;
revoke all on function private.has_application_profile() from public,anon,authenticated,service_role;
grant execute on function private.has_application_profile() to authenticated;
alter policy games_select_policy on public.games
  using ((select private.has_application_profile()) and (is_active or (select private.is_admin())));

create function public.get_my_account()
returns jsonb language plpgsql stable security definer set search_path='' as $get$
declare
  actor uuid:=auth.uid();
  details jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  select jsonb_build_object('account_id',a.account_id,'first_name',a.first_name,'last_name',a.last_name,
    'username',a.username,'display_preference',a.display_preference,
    'stay_logged_in_default',p.stay_logged_in_default)
    into details
    from private.account_details a join public.profiles p on p.id=a.account_id
    where a.account_id=actor;
  return details;
end $get$;

create function public.register_player_account(
  p_first_name text,p_last_name text,p_username text,p_display_preference text default 'username'
)
returns jsonb language plpgsql security definer set search_path='' as $register$
declare
  actor uuid:=auth.uid();
  first_name text:=normalize(btrim(p_first_name));
  last_name text:=normalize(btrim(p_last_name));
  details private.account_details%rowtype;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if first_name is null or last_name is null or p_username is null or p_display_preference is null
     or char_length(first_name) not between 1 and 48 or char_length(last_name) not between 1 and 48
     or first_name ~ '[[:cntrl:]]' or last_name ~ '[[:cntrl:]]'
     or p_username collate pg_catalog."C" !~ '^[A-Za-z][A-Za-z0-9_]{2,23}$'
     or p_display_preference not in ('username','first_name')
  then raise exception 'invalid_account_details' using errcode='22023'; end if;

  -- Legacy profiles can complete enrollment without changing their ID or role.
  -- The internal legacy display_name field is not used to render new accounts.
  insert into public.profiles(id,display_name) values (actor,'account:'||gen_random_uuid()::text)
    on conflict (id) do nothing;
  insert into private.account_details(account_id,first_name,last_name,username,display_preference)
    values (actor,first_name,last_name,p_username,p_display_preference) on conflict (account_id) do nothing;
  select * into details from private.account_details where account_id=actor;
  if (details.first_name,details.last_name,details.username,details.display_preference)
     is distinct from (first_name,last_name,p_username,p_display_preference)
  then raise exception 'account_already_registered' using errcode='22023'; end if;
  return public.get_my_account();
end $register$;

create function public.set_my_display_preference(p_display_preference text)
returns jsonb language plpgsql security definer set search_path='' as $preference$
declare actor uuid:=auth.uid();
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_display_preference is null or p_display_preference not in ('username','first_name') then
    raise exception 'invalid_display_preference' using errcode='22023';
  end if;
  update private.account_details set display_preference=p_display_preference where account_id=actor;
  if not found then raise exception 'account_unavailable' using errcode='42501'; end if;
  return public.get_my_account();
end $preference$;

create function public.find_player_by_username(p_username text)
returns jsonb language plpgsql stable security definer set search_path='' as $directory$
declare
  actor uuid:=auth.uid();
  player jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if not exists(select 1 from private.account_details where account_id=actor) then
    raise exception 'account_unavailable' using errcode='42501';
  end if;
  if p_username is null or p_username collate pg_catalog."C" !~ '^[A-Za-z][A-Za-z0-9_]{2,23}$' then
    raise exception 'invalid_username' using errcode='22023';
  end if;
  select jsonb_build_object('account_id',a.account_id,'username',a.username) into player
  from private.account_details a where lower(a.username collate pg_catalog."C")=lower(p_username collate pg_catalog."C");
  return player;
end $directory$;

-- Escalate first-name collisions to full names. If any display labels still
-- collide, use their owner's unique username. Propagate that choice when
-- the username would collide with another player's proposed label.
create or replace function private.get_authoritative_match_seats(p_match_id uuid)
returns jsonb language sql stable security invoker set search_path='' as $seats$
  with recursive seats as (
    select p.seat_index,p.status,p.is_ai and p.status='active' as active_ai,p.ai_tier,
      a.username,a.first_name,a.last_name,a.display_preference,
      (case when p.is_ai and p.status='active' then 'AI ' else 'Player ' end) || (p.seat_index+1)::text as placeholder
    from public.match_players p
    left join private.account_details a on a.account_id=p.user_id and not p.is_ai and p.status='active'
    where p.match_id=p_match_id
  ), preferred as (
    select s.*,
      case when s.display_preference='first_name' then
        case when exists (
          select 1 from seats r where r.seat_index<>s.seat_index and r.display_preference='first_name'
            and r.first_name collate private.caseless_display_name=s.first_name
        ) then s.first_name||' '||s.last_name else s.first_name end
      else coalesce(s.username,s.placeholder) end as label
    from seats s
  ), fallback(seat_index) as (
    select p.seat_index from preferred p where p.username is not null and p.label<>p.username and exists (
      select 1 from preferred r where r.seat_index<>p.seat_index
        and r.label collate private.caseless_display_name=p.label
    )
    union
    select p.seat_index from fallback f
    join preferred changed on changed.seat_index=f.seat_index
    join preferred p on p.seat_index<>changed.seat_index
      and p.label collate private.caseless_display_name=changed.username
    where p.username is not null and p.label<>p.username
  )
  select jsonb_agg(jsonb_build_object(
    'seat_index',p.seat_index,'status',p.status,'is_ai',p.active_ai,
    'ai_tier',case when p.active_ai then p.ai_tier end,
    'display_name',case when f.seat_index is null then p.label else p.username end
  ) order by p.seat_index)
  from preferred p left join fallback f on f.seat_index=p.seat_index
$seats$;

revoke all on function public.get_my_account(),public.register_player_account(text,text,text,text),
  public.set_my_display_preference(text),public.find_player_by_username(text)
  from public,anon,authenticated,service_role,amuslate_ai_worker;
commit;
