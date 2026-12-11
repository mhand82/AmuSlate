-- Preview integration database only. Keep reserved seats private until a match starts.
begin;
create function public.list_my_connect_four_lobbies(p_limit integer default 50,
  p_before_created_at timestamptz default null,p_before_match_id uuid default null)
returns jsonb language plpgsql stable security definer set search_path='' as $$
declare result jsonb;
begin
  if p_limit is null or p_limit not between 1 and 50
     or (p_before_created_at is null) <> (p_before_match_id is null) then
    raise exception 'invalid_lobby_page' using errcode='22023';
  end if;
  select coalesce(jsonb_agg(lobby order by lobby.created_at desc, lobby.match_id desc),'[]'::jsonb) into result
  from (
    select m.id as match_id, m.created_at, m.version, own.status as seat_status,
      case when own.status='invited' then
        private.get_authoritative_match_seats(m.id)->0->>'display_name' end as invited_by,
      case when m.creator_id=auth.uid() and own.seat_index=0 then
        (select a.username from private.account_details a where a.account_id=opponent.user_id)
      end as invited_username,
      m.creator_id=auth.uid() and own.seat_index=0 and opponent.status='invited' as can_withdraw,
      m.creator_id=auth.uid() and own.seat_index=0 and opponent.status='active' as can_start
    from public.matches m
    join public.match_players own on own.match_id=m.id and own.user_id=auth.uid()
      and not own.is_ai and own.status in ('invited','active')
    join public.match_players opponent on opponent.match_id=m.id and opponent.seat_index=1-own.seat_index
      and not opponent.is_ai
    where m.game_id='connect_four' and m.game_mode='online' and m.status='pending'
      and m.engine_id is null and own.seat_index in (0,1)
      and (p_before_match_id is null or (m.created_at,m.id)<(p_before_created_at,p_before_match_id))
    order by m.created_at desc,m.id desc limit p_limit
  ) lobby;
  return result;
end $$;
create function public.decline_connect_four_invitation(p_match_id uuid)
returns boolean language plpgsql security definer set search_path='' as $$
declare current_status text;
begin
  select m.status into current_status
  from public.matches m
  where m.id=p_match_id and m.game_id='connect_four' and m.game_mode='online'
    and m.engine_id is null and exists (select 1 from public.match_players p
      where p.match_id=m.id and p.user_id=auth.uid() and p.seat_index=1 and not p.is_ai and p.status='invited')
  for update;
  if not found or not exists (select 1 from public.match_players p where p.match_id=p_match_id
     and p.user_id=auth.uid() and p.seat_index=1 and not p.is_ai and p.status='invited') then raise exception 'invitation_unavailable' using errcode='42501'; end if;
  if current_status='cancelled' then return true; end if;
  if current_status<>'pending' then raise exception 'match_not_pending' using errcode='55000'; end if;
  update public.matches set status='cancelled', version=version+1, updated_at=now() where id=p_match_id;
  return true;
end $$;
-- Acceptance and authoritative start take the same match row lock.
create function public.withdraw_connect_four_invitation(p_match_id uuid)
returns boolean language plpgsql security definer set search_path='' as $$
declare current_status text;
begin
  select m.status into current_status from public.matches m
    where m.id=p_match_id and m.creator_id=auth.uid() and m.game_id='connect_four' and m.game_mode='online'
      and exists(select 1 from public.match_players p where p.match_id=m.id and p.seat_index=0
        and p.user_id=auth.uid() and p.status='active' and not p.is_ai)
    for update;
  if not found then raise exception 'invitation_unavailable' using errcode='42501'; end if;
  if not exists(select 1 from public.match_players p where p.match_id=p_match_id and p.seat_index=1
      and p.status='invited' and not p.is_ai) then
    raise exception 'invitation_not_pending' using errcode='55000';
  end if;
  if current_status='cancelled' then return true; end if;
  if current_status<>'pending' then raise exception 'invitation_not_pending' using errcode='55000'; end if;
  update public.matches set status='cancelled',version=version+1,updated_at=now() where id=p_match_id;
  return true;
end $$;
revoke all on function public.withdraw_connect_four_invitation(uuid) from public,anon,authenticated,service_role;
grant execute on function public.withdraw_connect_four_invitation(uuid) to authenticated;
revoke all on function public.list_my_connect_four_lobbies(integer,timestamptz,uuid),public.decline_connect_four_invitation(uuid) from public, anon, service_role;
grant execute on function public.list_my_connect_four_lobbies(integer,timestamptz,uuid),public.decline_connect_four_invitation(uuid) to authenticated;
commit;
