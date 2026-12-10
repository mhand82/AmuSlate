-- NONDEPLOYABLE DEVELOPMENT DRAFT. Client execution is disabled by default.
begin;

-- Preserve legacy lobby/table reads. Pinned state is served through
-- membership-filtered projections without creator or player account IDs.
alter policy matches_select_policy on public.matches
  using (engine_id is null and ((select private.is_admin()) or (select private.is_match_participant(id))));
alter policy match_players_select_policy on public.match_players
  using (exists (
    select 1 from public.matches m where m.id=match_players.match_id and m.engine_id is null
  ));

create function public.start_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language sql volatile security definer set search_path=''
as $$ select private.start_authoritative_match(p_match_id,p_action_id,p_expected_version) $$;

create function public.apply_authoritative_command(
  p_match_id uuid,p_action_id uuid,p_expected_version integer,p_command jsonb
)
returns jsonb language sql volatile security definer set search_path=''
as $$ select private.apply_authoritative_command(p_match_id,p_action_id,p_expected_version,p_command) $$;

create function public.quit_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language sql volatile security definer set search_path=''
as $$ select private.quit_authoritative_match(p_match_id,p_action_id,p_expected_version) $$;

create function public.cancel_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language sql volatile security definer set search_path=''
as $$ select private.cancel_authoritative_match(p_match_id,p_action_id,p_expected_version) $$;

create function private.get_authoritative_match_seats(p_match_id uuid)
returns jsonb language sql stable security invoker set search_path='' as $seats$
  select jsonb_agg(jsonb_build_object(
    'seat_index',p.seat_index,'status',p.status,'is_ai',p.is_ai and p.status='active',
    'ai_tier',case when p.status='active' then p.ai_tier end,
    'display_name',(case when p.is_ai and p.status='active' then 'AI ' else 'Player ' end)
      || (p.seat_index+1)::text
  ) order by p.seat_index)
  from public.match_players p where p.match_id=p_match_id
$seats$;

create function public.get_authoritative_match(p_match_id uuid)
returns jsonb language plpgsql stable security definer set search_path='' as $snapshot$
declare
  actor uuid:=auth.uid();
  snapshot jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null then raise exception 'invalid_match_id' using errcode='22023'; end if;

  select jsonb_build_object(
    'match_id',m.id,'game_id',m.game_id,'game_mode',m.game_mode,'engine_id',m.engine_id,
    'rules_version',m.rules_version,'status',m.status,'version',m.version,
    'active_seat',m.active_seat,'your_seat',own.seat_index,'updated_at',m.updated_at,
    'can_cancel',m.status='active' and m.creator_id=actor and own.seat_index=0,
    'public_state',m.public_state,
    'seats',private.get_authoritative_match_seats(m.id)
  ) into snapshot
  from public.matches m
  join public.match_players own on own.match_id=m.id
  where m.id=p_match_id and m.engine_id is not null
    and own.user_id=actor and own.status='active' and not own.is_ai;

  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  return snapshot;
end $snapshot$;

create function public.list_authoritative_matches(
  p_limit integer default 20,p_before_created_at timestamptz default null,p_before_match_id uuid default null
)
returns jsonb language plpgsql stable security definer set search_path='' as $listing$
declare
  actor uuid:=auth.uid();
  matches jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_limit is null or p_limit not between 1 and 50
     or (p_before_created_at is null)<>(p_before_match_id is null) then
    raise exception 'invalid_match_page' using errcode='22023';
  end if;

  select coalesce(jsonb_agg(page order by page.created_at desc,page.match_id desc),'[]'::jsonb) into matches
  from (
    select m.id as match_id,m.game_id,m.status,m.version,m.active_seat,own.seat_index as your_seat,
      m.created_at,m.updated_at
    from public.match_players own
    join public.matches m on m.id=own.match_id
    where own.user_id=actor and own.status='active' and not own.is_ai and m.engine_id is not null
      and (p_before_match_id is null or (m.created_at,m.id)<(p_before_created_at,p_before_match_id))
    order by m.created_at desc,m.id desc limit p_limit
  ) page;
  return matches;
end $listing$;

revoke all on function public.start_authoritative_match(uuid,uuid,integer),
  public.apply_authoritative_command(uuid,uuid,integer,jsonb),public.quit_authoritative_match(uuid,uuid,integer),
  public.cancel_authoritative_match(uuid,uuid,integer),public.get_authoritative_match(uuid),
  public.list_authoritative_matches(integer,timestamptz,uuid)
  from public,anon,authenticated,service_role,amuslate_ai_worker;
revoke all on function private.get_authoritative_match_seats(uuid)
  from public,anon,authenticated,service_role,amuslate_ai_worker;
-- Public API activation requires a separate reviewed grant step.
commit;
