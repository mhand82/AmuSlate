-- Isolated preview. Preferences and eligible events only; there is no delivery worker.
begin;
create table private.human_game_alert_preferences (
  account_id uuid references auth.users(id) on delete cascade,
  event_type text check (event_type in ('invitation','your_turn','message','game_over')),
  channel text check (channel in ('email','sms')),
  primary key(account_id,event_type,channel)
);
create table private.human_game_alert_events (
  account_id uuid not null,
  event_type text not null,
  channel text not null,
  match_id uuid references public.matches(id) on delete cascade,
  event_key text not null,
  created_at timestamptz not null default now(),
  foreign key(account_id,event_type,channel)
    references private.human_game_alert_preferences on delete cascade,
  primary key(account_id,event_type,channel,match_id,event_key)
);
create index human_game_alerts_by_match on private.human_game_alert_events(match_id,event_type);
alter table private.human_game_alert_preferences enable row level security;
alter table private.human_game_alert_events enable row level security;
revoke all on private.human_game_alert_preferences,private.human_game_alert_events from public,anon,authenticated,service_role;

create function public.get_my_human_game_alerts() returns jsonb
language sql stable security definer set search_path='' as $$
  select coalesce(jsonb_agg(jsonb_build_object('event',event_type,'channel',channel)
    order by event_type,channel),'[]'::jsonb)
  from private.human_game_alert_preferences where account_id=auth.uid()
$$;
create function public.set_my_human_game_alert(p_event text,p_channel text,p_enabled boolean) returns boolean
language plpgsql security definer set search_path='' as $$
declare actor uuid:=auth.uid();
begin
  if actor is null then raise exception 'authentication_required' using errcode='42501'; end if;
  if p_event is null or p_event not in ('invitation','your_turn','message','game_over')
     or p_channel is null or p_channel not in ('email','sms') or p_enabled is null then
    raise exception 'invalid_preference' using errcode='22023';
  end if;
  if p_enabled then
    insert into private.human_game_alert_preferences values(actor,p_event,p_channel) on conflict do nothing;
  else
    delete from private.human_game_alert_preferences where account_id=actor and event_type=p_event and channel=p_channel;
  end if;
  return p_enabled;
end $$;

create function private.stage_human_game_alert(p_match uuid,p_recipient uuid,p_event text,p_key text)
returns void language sql security definer set search_path='' as $$
  insert into private.human_game_alert_events(account_id,event_type,channel,match_id,event_key)
  select pref.account_id,p_event,pref.channel,p_match,p_key from private.human_game_alert_preferences pref
  where pref.account_id=p_recipient and pref.event_type=p_event
    and exists(select 1 from public.matches m where m.id=p_match and m.game_mode='online')
    and exists(select 1 from public.match_players p where p.match_id=p_match and p.user_id=p_recipient
      and not p.is_ai and p.status in ('invited','active'))
    and exists(select 1 from public.match_players p where p.match_id=p_match and p.user_id<>p_recipient
      and not p.is_ai and p.status in ('invited','active'))
    and not exists(select 1 from public.match_players p where p.match_id=p_match and p.is_ai)
  for key share of pref
  on conflict do nothing
$$;
create function private.stage_human_game_events() returns trigger
language plpgsql security definer set search_path='' as $$
declare recipient uuid;
begin
  if tg_table_name='match_players' then
    if tg_op='UPDATE' then
      if new.is_ai and not old.is_ai then
        -- The remaining player now faces an AI. Neither seat has a pending human-game alert.
        delete from private.human_game_alert_events where match_id=new.match_id;
      elsif old.status='invited' and new.status<>'invited' then
        delete from private.human_game_alert_events
        where match_id=old.match_id and account_id=old.user_id and event_type='invitation';
      end if;
    elsif new.status='invited' and not new.is_ai then
      perform private.stage_human_game_alert(new.match_id,new.user_id,'invitation',new.seat_index::text);
    end if;
  elsif tg_table_name='match_messages' then
    for recipient in select user_id from public.match_players where match_id=new.match_id
      and status='active' and not is_ai and user_id<>new.sender_id loop
      perform private.stage_human_game_alert(new.match_id,recipient,'message',new.id::text);
    end loop;
  elsif old.status='pending' and new.status='cancelled' then
    delete from private.human_game_alert_events where match_id=new.id and event_type='invitation';
  elsif new.engine_id is not null then
    if old.status='active' and (new.status<>'active' or old.active_seat is distinct from new.active_seat) then
      delete from private.human_game_alert_events where match_id=new.id and event_type='your_turn';
    end if;
    if new.status='active' and (old.status<>new.status or old.active_seat is distinct from new.active_seat) then
      select user_id into recipient from public.match_players where match_id=new.id and seat_index=new.active_seat;
      perform private.stage_human_game_alert(new.id,recipient,'your_turn',new.version::text);
    elsif new.status='completed' and old.status<>new.status then
      for recipient in select user_id from public.match_players where match_id=new.id and status='active' and not is_ai loop
        perform private.stage_human_game_alert(new.id,recipient,'game_over',new.version::text);
      end loop;
    end if;
  end if;
  return null;
end $$;
create trigger stage_invitation after insert or update of status,is_ai on public.match_players for each row execute function private.stage_human_game_events();
create trigger stage_message after insert on public.match_messages for each row execute function private.stage_human_game_events();
create trigger stage_match_event after update of status,active_seat on public.matches for each row execute function private.stage_human_game_events();
revoke all on function private.stage_human_game_alert(uuid,uuid,text,text),private.stage_human_game_events(),
  public.get_my_human_game_alerts(),public.set_my_human_game_alert(text,text,boolean)
  from public,anon,authenticated,service_role;
grant execute on function public.get_my_human_game_alerts(),public.set_my_human_game_alert(text,text,boolean) to authenticated;
commit;
