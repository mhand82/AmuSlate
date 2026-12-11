-- Isolated preview database. Reuse the existing message rows and server-owned match seats.
begin;
create policy legacy_message_rows on public.match_messages as restrictive
  for all to authenticated using (exists (
    select 1 from public.matches m where m.id=match_id and m.engine_id is null
  )) with check (exists (
    select 1 from public.matches m where m.id=match_id and m.engine_id is null
  ));

create function public.read_my_match_messages(p_match_id uuid,
  p_before_created_at timestamptz default null,p_before_id uuid default null,p_limit integer default 50)
returns jsonb language plpgsql stable security definer set search_path='' as $$
declare result jsonb;
begin
  if not exists (
    select 1 from public.matches m join public.match_players p on p.match_id=m.id
    where m.id=p_match_id and m.engine_id='connect_four' and m.game_mode='online'
      and p.user_id=auth.uid() and p.status='active' and not p.is_ai
  ) then raise exception 'match_access_denied' using errcode='42501'; end if;
  if (p_before_created_at is null) <> (p_before_id is null) then
    raise exception 'incomplete_message_cursor' using errcode='22023';
  end if;
  if p_limit is null or p_limit not between 1 and 50 then
    raise exception 'invalid_message_limit' using errcode='22023';
  end if;
  select coalesce(jsonb_agg(page order by page.created_at,page.id),'[]'::jsonb) into result
  from (
    select id,coalesce(body,case quick_reply_code when 'good_move' then 'Good move!'
      when 'congrats' then 'Congrats!' when 'thoughts' then 'Thoughts?' end) as body,
      quick_reply_code,created_at,sender_id=auth.uid() as mine
    from public.match_messages where match_id=p_match_id
    and (p_before_id is null or (created_at,id)<(p_before_created_at,p_before_id))
    order by created_at desc,id desc limit p_limit
  ) page;
  return result;
end $$;

-- A lost acknowledgement can outlive the fifty-message history window.
create function public.has_my_match_message(p_match_id uuid,p_message_id uuid)
returns boolean language sql stable security definer set search_path='' as $$
  select exists (
    select 1 from public.match_messages msg
    join public.matches m on m.id=msg.match_id
    join public.match_players p on p.match_id=m.id and p.user_id=msg.sender_id
    where msg.id=p_message_id and msg.match_id=p_match_id and msg.sender_id=auth.uid()
      and m.engine_id='connect_four' and m.game_mode='online' and p.status='active' and not p.is_ai
  );
$$;

create function public.send_human_match_message(p_match_id uuid,p_message_id uuid,p_body text)
returns uuid language plpgsql security definer set search_path='' as $$
declare actor uuid:=auth.uid(); message text:=btrim(p_body);
begin
  perform 1 from public.matches m join public.match_players p on p.match_id=m.id
    where m.id=p_match_id and m.engine_id='connect_four' and m.game_mode='online'
      and p.user_id=actor and p.status='active' and not p.is_ai for share of m,p;
  if not found then raise exception 'match_access_denied' using errcode='42501'; end if;
  if message is null or char_length(message) not between 1 and 240 or p_message_id is null then
    raise exception 'invalid_message' using errcode='22023';
  end if;
  if exists (select 1 from public.match_messages where id=p_message_id and match_id=p_match_id
       and sender_id=actor and body=message) then return p_message_id; end if;
  if not exists (select 1 from public.matches where id=p_match_id and status='active')
     or not exists (select 1 from public.match_players where match_id=p_match_id and user_id<>actor
       and not is_ai and status='active') then raise exception 'no_human_opponent' using errcode='55000'; end if;
  insert into public.match_messages(id,match_id,sender_id,body,quick_reply_code)
    values(p_message_id,p_match_id,actor,message,case message when 'Good move!' then 'good_move'
      when 'Congrats!' then 'congrats' when 'Thoughts?' then 'thoughts' end) on conflict(id) do nothing;
  if not found and not exists (select 1 from public.match_messages where id=p_message_id and match_id=p_match_id
      and sender_id=actor and body=message) then raise exception 'message_conflict' using errcode='22023'; end if;
  return p_message_id;
end $$;
revoke all on function public.read_my_match_messages(uuid,timestamptz,uuid,integer),public.has_my_match_message(uuid,uuid),public.send_human_match_message(uuid,uuid,text)
  from public,anon,service_role;
grant execute on function public.read_my_match_messages(uuid,timestamptz,uuid,integer),public.has_my_match_message(uuid,uuid),public.send_human_match_message(uuid,uuid,text)
  to authenticated;
commit;
