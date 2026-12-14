-- One read for the signed-in beta lobby. Only public beta labels leave the directory.
create function public.beta_lobby_overview()
returns jsonb language plpgsql stable security definer set search_path='' as $$
declare actor uuid := auth.uid();
begin
  if not exists (select 1 from private.beta_roster where account_id=actor and number>=0)
    then raise exception 'human_beta_account_required' using errcode='42501'; end if;
  return jsonb_build_object(
    'players', (select coalesce(jsonb_agg(r.label order by r.number),'[]'::jsonb)
      from private.beta_roster r join private.account_details a using(account_id)
      where r.number>=0 and r.account_id<>actor),
    'games', (select coalesce(jsonb_agg(g.id),'[]'::jsonb)
      from public.games g where g.id='connect_four' and g.is_active),
    'updates', (select coalesce(jsonb_agg(to_jsonb(notice) - 'changed' order by changed desc),'[]'::jsonb)
      from (
        select m.id as match_id, m.game_id, m.version, m.updated_at as changed, r.label as opponent,
          case
            when m.status='pending' and me.status='invited' then 'invitation'
            when m.status='pending' and m.creator_id=actor and other.status='active' then 'accepted'
            when m.status='active' and m.active_seat=me.seat_index then
              case when m.version<=3 then 'start' else 'move' end
            when m.status='active' and m.version=3 and m.creator_id<>actor then 'started'
            when m.status='completed' and m.updated_at>now()-interval '1 day' then 'finished'
          end as kind
        from public.match_players me join public.matches m on m.id=me.match_id
          join public.match_players other on other.match_id=m.id and other.seat_index=1-me.seat_index
          join private.beta_roster r on r.account_id=other.user_id
        where me.user_id=actor and me.status in ('active','invited') and not me.is_ai
          and m.game_mode='online' and m.game_id='connect_four' and me.seat_index in (0,1)
      ) notice where kind is not null)
  );
end $$;
revoke all on function public.beta_lobby_overview() from public, anon, service_role;
grant execute on function public.beta_lobby_overview() to authenticated;
