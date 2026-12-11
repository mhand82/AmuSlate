-- Preview-only extension of the pinned human match list. Resolve display labels
-- for the authorized page using the same table-specific policy as the board.
begin;
create or replace function public.list_authoritative_matches(
  p_limit integer default 20,p_before_created_at timestamptz default null,p_before_match_id uuid default null
)
returns jsonb language plpgsql stable security definer set search_path='' as $$
declare actor uuid:=auth.uid(); result jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_limit is null or p_limit not between 1 and 50
     or (p_before_created_at is null)<>(p_before_match_id is null) then
    raise exception 'invalid_match_page' using errcode='22023';
  end if;
  with page as materialized (
    select m.id as match_id,m.game_id,m.status,m.version,m.active_seat,own.seat_index as your_seat,
      m.created_at,m.updated_at
    from public.match_players own join public.matches m on m.id=own.match_id
    where own.user_id=actor and own.status='active' and not own.is_ai and m.engine_id is not null
      and (p_before_match_id is null or (m.created_at,m.id)<(p_before_created_at,p_before_match_id))
    order by m.created_at desc,m.id desc limit p_limit
  )
  select coalesce(jsonb_agg(to_jsonb(page) || jsonb_build_object('opponent_display_name',
    case when game_id='connect_four' then private.get_authoritative_match_seats(match_id)
      ->(1-your_seat)->>'display_name' end)
    order by created_at desc,match_id desc),'[]'::jsonb) into result from page;
  return result;
end $$;
commit;
