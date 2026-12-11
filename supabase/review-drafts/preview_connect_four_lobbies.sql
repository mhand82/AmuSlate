-- Preview integration database only. Keep reserved seats private until a match starts.
begin;
create function public.list_my_connect_four_lobbies()
returns jsonb language sql stable security definer set search_path='' as $$
  select coalesce(jsonb_agg(lobby order by lobby.created_at desc, lobby.match_id desc),'[]'::jsonb)
  from (
    select m.id as match_id, m.created_at, m.version, own.status as seat_status,
      m.creator_id=auth.uid() and own.seat_index=0 and opponent.status='active' as can_start
    from public.matches m
    join public.match_players own on own.match_id=m.id and own.user_id=auth.uid()
      and not own.is_ai and own.status in ('invited','active')
    join public.match_players opponent on opponent.match_id=m.id and opponent.seat_index=1-own.seat_index
      and not opponent.is_ai
    where m.game_id='connect_four' and m.game_mode='online' and m.status='pending'
      and m.engine_id is null and own.seat_index in (0,1)
    order by m.created_at desc,m.id desc limit 50
  ) lobby
$$;
revoke all on function public.list_my_connect_four_lobbies() from public, anon, service_role;
grant execute on function public.list_my_connect_four_lobbies() to authenticated;
commit;
