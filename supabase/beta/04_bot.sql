create or replace function public.list_my_connect_four_lobbies(p_limit integer default 50,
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
        (select a.label from private.beta_roster a where a.account_id=opponent.user_id)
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

-- Only respond to explicit invitations. The account is a normal player with
-- no privileged JWT or persistent credential in the scheduler.
do $enroll$
declare actor uuid; old_sub text:=current_setting('request.jwt.claim.sub',true);
begin
 select u.id into strict actor from auth.users u join private.beta_roster r on r.address=lower(u.email)
 where r.number=-1 and u.email_confirmed_at is not null;
 perform set_config('request.jwt.claim.sub',actor::text,true);
 perform public.register_player_account('Beta','Bot','BetaTestBot','username');
 if not exists(select from public.profiles where id=actor and role='user')
   or exists(select from private.preview_site_owner where account_id=actor)
   or exists(select from private.admin_permissions where account_id=actor) then raise exception 'unexpected_bot_role'; end if;
 perform set_config('request.jwt.claim.sub',coalesce(old_sub,''),true);
end $enroll$;

create function private.beta_bot_tick() returns boolean language plpgsql security definer set search_path='' as $$
declare actor uuid; job record; old_sub text:=current_setting('request.jwt.claim.sub',true);
begin
 select r.account_id into strict actor from private.beta_roster r join public.profiles p on p.id=r.account_id
 where r.number=-1 and p.role='user' and not exists(select from private.preview_site_owner where account_id=p.id);
 select m.id,m.version,m.public_state,p.status,p.seat_index into job
 from public.matches m join public.match_players p on p.match_id=m.id
 where p.user_id=actor and not p.is_ai and m.game_id='connect_four' and m.game_mode='online'
 and ((m.status='pending' and p.status='invited' and exists(select from public.games where id=m.game_id and is_active))
 or (m.status='active' and m.engine_id='connect_four' and p.status='active' and m.active_seat=p.seat_index))
 order by m.updated_at,m.id limit 1 for update of m skip locked;
 if not found then return false; end if;
 perform set_config('request.jwt.claim.sub',actor::text,true);
 if job.status='invited' then perform public.accept_match_invitation(job.id);
 else perform public.apply_authoritative_command(job.id,gen_random_uuid(),job.version,
   private.connect_four_v1_ai_command(job.public_state,job.seat_index)); end if;
 perform set_config('request.jwt.claim.sub',coalesce(old_sub,''),true);
 return true;
end $$;
revoke all on function private.beta_bot_tick() from public,anon,authenticated,service_role;
grant execute on function private.beta_bot_tick() to amuslate_ai_worker;
select cron.schedule('amuslate-beta-bot','30 seconds','set local role amuslate_ai_worker; select private.beta_bot_tick();');
