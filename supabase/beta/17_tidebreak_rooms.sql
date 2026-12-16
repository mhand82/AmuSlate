-- Staging migration 20261215034345, already applied. Requires private.save_actor() from 15_browser_saves.sql.
create table private.tidebreak_rooms(
 code text primary key,
 host_id uuid not null references auth.users(id) on delete cascade,
 guest_id uuid references auth.users(id) on delete cascade,
 host_frame text not null,
 guest_frame text,
 touched timestamptz not null default now(),
 check(host_id<>guest_id)
);
alter table private.tidebreak_rooms enable row level security;
revoke all on private.tidebreak_rooms from public,anon,authenticated,service_role;
create function public.tidebreak_exchange(p_frame text) returns text
language plpgsql security definer set search_path='' as $$
declare
 actor uuid:=private.save_actor();
 room text:=left(p_frame,12);
 is_host boolean:=substr(p_frame,13,1)='0';
 r private.tidebreak_rooms;
 payload jsonb;
begin
 if actor is null or p_frame is null or octet_length(p_frame)>250 or p_frame !~ '^[A-F0-9]{12}[01]' then
  raise exception 'Invalid frame';
 end if;
 payload:=substr(p_frame,14)::jsonb;
 if jsonb_typeof(payload)<>'array' or jsonb_array_length(payload)<>4 or
    payload->>1 not in ('0','1') or jsonb_typeof(payload->2)<>'string' then
  raise exception 'Invalid payload';
 end if;
 select * into r from private.tidebreak_rooms where code=room for update;
 if not found then
  if not is_host then return null; end if;
  delete from private.tidebreak_rooms where touched<now()-interval '1 day';
  if (select count(*) from private.tidebreak_rooms where host_id=actor)>=50 then return null; end if;
  insert into private.tidebreak_rooms(code,host_id,host_frame) values(room,actor,p_frame);
  return '';
 end if;
 if r.touched<now()-interval '1 day' then return null; end if;
 if is_host then
  if actor<>r.host_id then return null; end if;
  if r.host_frame<>p_frame or r.touched<now()-interval '1 minute' then
   update private.tidebreak_rooms set host_frame=p_frame,touched=now() where code=room;
  end if;
  return coalesce(r.guest_frame,'');
 else
  if actor=r.host_id or (r.guest_id is not null and actor<>r.guest_id) then return null; end if;
  if r.guest_frame is distinct from p_frame or r.touched<now()-interval '1 minute' then
   update private.tidebreak_rooms set guest_id=actor,guest_frame=p_frame,touched=now() where code=room;
  end if;
  return r.host_frame;
 end if;
end $$;
revoke all on function public.tidebreak_exchange(text) from public,anon,service_role;
grant execute on function public.tidebreak_exchange(text) to authenticated;
