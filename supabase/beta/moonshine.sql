-- Staging only. The game service alone sees sealed orders.
create schema if not exists trail_private;
revoke all on schema trail_private from public,anon,authenticated;
create table trail_private.rooms (
 code text primary key check (code ~ '^[A-Z2-9]{8}$'),
 host uuid not null,
 guest uuid check (guest<>host),
 version bigint not null default 1,
 state jsonb not null,
 expires_at timestamptz not null default (now()+interval '7 days')
);
alter table trail_private.rooms enable row level security;
create index trail_expiry on trail_private.rooms(expires_at);
create index trail_host on trail_private.rooms(host);
create function public.trail_room(p_actor uuid,p_code text,p_op text,p_version bigint default 0,p_state jsonb default null)
returns jsonb language plpgsql security definer set search_path='' as $$
declare r trail_private.rooms;
begin
 if p_op='host' then
  delete from trail_private.rooms where expires_at<=now();
  if (select count(*) from trail_private.rooms where host=p_actor and guest is null)>=12 then return 'false'::jsonb; end if;
  insert into trail_private.rooms(code,host,state) values(p_code,p_actor,p_state) on conflict do nothing returning * into r;
 elsif p_op='open' then
  select * into r from trail_private.rooms where code=p_code and expires_at>now() and (host=p_actor or guest=p_actor or guest is null);
 elsif p_op='save' then
  update trail_private.rooms set state=p_state,version=version+1,expires_at=now()+interval '7 days',
    guest=case when host<>p_actor and guest is null then p_actor else guest end
   where code=p_code and version=p_version and expires_at>now() and (host=p_actor or guest=p_actor or guest is null) returning * into r;
 end if;
 if r.code is null then return null; end if;
 return jsonb_build_object('version',r.version,'state',r.state,'seat',case when r.host=p_actor then 0 when r.guest=p_actor then 1 else -1 end);
end $$;
revoke all on function public.trail_room(uuid,text,text,bigint,jsonb) from public,anon,authenticated;
grant execute on function public.trail_room(uuid,text,text,bigint,jsonb) to service_role;
