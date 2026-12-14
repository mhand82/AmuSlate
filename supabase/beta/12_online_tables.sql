-- Isolated beta only. Service RPCs receive the verified Auth user from the Edge Function.
begin;
create table private.online_tables (
 id uuid primary key,
 first_id uuid not null references auth.users on delete cascade,
 second_id uuid not null references auth.users on delete cascade,
 check(first_id<>second_id),
 status text not null check(status in ('pending','active','completed','cancelled')),
 version integer not null default 0,
 state jsonb not null,
 updated_at timestamptz not null default now()
);
create index online_first on private.online_tables(first_id, updated_at desc);
create index online_second on private.online_tables(second_id, updated_at desc);
create table private.online_history (
 match_id uuid references private.online_tables on delete cascade,
 version integer,
 seat integer not null,
 command jsonb not null,
 played_at timestamptz not null default now(),
 primary key(match_id,version)
);
alter table private.online_tables enable row level security;
alter table private.online_history enable row level security;
revoke all on private.online_tables,private.online_history from public,anon,authenticated,service_role;

create function public.online_table_rpc(actor uuid,request jsonb)
returns jsonb language plpgsql security definer set search_path='' as $$
declare
 op text:=request->>'op';
 target uuid:=(request->>'id')::uuid;
 opponent uuid;
 m private.online_tables;
begin
 if not exists(select from private.beta_roster r join private.account_details a using(account_id)
    where r.number>=0 and r.account_id=actor) then raise insufficient_privilege; end if;
 if op='list' then
   return (select coalesce(jsonb_agg(to_jsonb(x) order by x.updated_at desc),'[]') from (
    select t.id,t.version,t.status,t.updated_at,t.state->>'game_slug' as game_slug,
      (t.state->>'turn')::int as turn,(t.state->>'winner')::int as winner,
      (actor=t.second_id)::int as seat,r.label as opponent
    from private.online_tables t join private.beta_roster r
    on r.account_id=case when actor=t.first_id then t.second_id else t.first_id end
    where actor in (t.first_id,t.second_id) and t.status<>'cancelled'
   ) x);
 elsif op='invite' then
   select r.account_id into strict opponent from private.beta_roster r join private.account_details a using(account_id)
     where r.number>=0 and r.label=request->>'player' and r.account_id<>actor;
   if exists(select from public.games where id=request->'state'->>'game_slug' and not is_active)
     then raise insufficient_privilege; end if;
   insert into private.online_tables(id,first_id,second_id,status,state)
     values(target,actor,opponent,'pending',request->'state') on conflict(id) do nothing;
   if not exists(select from private.online_tables t where t.id=target and t.first_id=actor and
      t.second_id=opponent and t.state->>'game_slug'=request->'state'->>'game_slug') then raise insufficient_privilege; end if;
   return 'true';
 elsif op='read' then
   select * into strict m from private.online_tables where id=target and actor in(first_id,second_id);
   return jsonb_build_object('state',m.state,'status',m.status,'version',m.version,'seat',(actor=m.second_id)::int);
 elsif op='commit' then
   update private.online_tables t set version=t.version+1,updated_at=clock_timestamp(),
    state=request->'state',status=request->>'status'
   where t.id=target and actor in(t.first_id,t.second_id) and t.version=(request->>'version')::int
    and t.state->>'game_slug'=request->'state'->>'game_slug'
    and case request->>'action'
     when 'accept' then t.status='pending' and actor=t.second_id
     when 'cancel' then t.status='pending'
     when 'forfeit' then t.status='active'
     when 'move' then t.status='active' and (actor=t.second_id)::int=(t.state->>'turn')::int
     else false end returning * into m;
   if not found then raise serialization_failure; end if;
   insert into private.online_history(match_id,version,seat,command)
   values(target,m.version,(actor=m.second_id)::int,request-'state');
   return 'true';
 end if;
 raise invalid_parameter_value;
end $$;
revoke all on function public.online_table_rpc(uuid,jsonb) from public,anon,authenticated;
grant execute on function public.online_table_rpc(uuid,jsonb) to service_role;
commit;
