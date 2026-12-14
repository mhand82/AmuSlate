-- Only the trusted generator can issue links. The Edge Function redeems them.
create table private.beta_activation (
  number int primary key references private.beta_roster(number) on delete cascade check(number>0),
  address text not null, digest text unique not null check(digest ~ '^[0-9a-f]{64}$'),
  expires_at timestamptz not null
);
create table private.beta_reset_requests (
  actor uuid primary key references auth.users(id) on delete cascade,
  requested_at timestamptz not null default now()
);
alter table private.beta_activation enable row level security;
alter table private.beta_reset_requests enable row level security;
revoke all on private.beta_activation, private.beta_reset_requests from public,anon,authenticated,service_role;

create function public.issue_beta_activation(p_email text,p_digest text) returns timestamptz
language plpgsql security definer set search_path='' as $$
declare r private.beta_roster; deadline timestamptz:=clock_timestamp()+interval '48 hours';
begin
  select * into r from private.beta_roster where address=lower(btrim(p_email))
    and number>0 and account_id is null for update;
  if not found or exists(select from auth.users where lower(email)=r.address) then
    raise exception 'no_pending_reservation'; end if;
  insert into private.beta_activation(number,address,digest,expires_at)
    values(r.number,r.address,p_digest,deadline)
    on conflict(number) do update set digest=excluded.digest,address=excluded.address,expires_at=excluded.expires_at;
  return deadline;
end $$;

create function public.claim_beta_activation(p_digest text) returns text
language sql security definer set search_path='' as $$
  delete from private.beta_activation a using private.beta_roster r
  where a.digest=p_digest and a.expires_at>clock_timestamp() and r.number=a.number
    and r.address=a.address and r.account_id is null and r.number>0
    and not exists(select from auth.users u where lower(u.email)=r.address)
  returning a.address
$$;

-- Repeated requests never generate a link or overwrite an existing password.
create function public.request_beta_reset(p_email text) returns void
language sql security definer set search_path='' as $$
  insert into private.beta_reset_requests(actor)
    select u.id from private.beta_roster r join auth.users u on lower(u.email)=r.address
    where r.address=lower(btrim(p_email)) and r.number>0 and u.email_confirmed_at is not null
      and (r.account_id is null or r.account_id=u.id)
    on conflict(actor) do nothing
$$;

create function public.beta_reset_inbox(p_close uuid default null) returns jsonb
language plpgsql security definer set search_path='' as $$
begin
  perform private.beta_owner();
  if p_close is not null then delete from private.beta_reset_requests where actor=p_close; end if;
  return coalesce((select jsonb_agg(jsonb_build_object('id',q.actor,'label',r.label,'address',r.address,
      'requested',q.requested_at) order by q.requested_at)
    from private.beta_reset_requests q join auth.users u on q.actor=u.id
    join private.beta_roster r on r.address=lower(u.email) and r.number>0
    where r.account_id is null or r.account_id=u.id),'[]');
end $$;

revoke all on function public.issue_beta_activation(text,text),public.claim_beta_activation(text),
  public.request_beta_reset(text),public.beta_reset_inbox(uuid) from public,anon,authenticated,service_role;
grant execute on function public.issue_beta_activation(text,text),public.claim_beta_activation(text),
  public.request_beta_reset(text) to service_role;
grant execute on function public.beta_reset_inbox(uuid) to authenticated;
