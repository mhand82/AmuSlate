-- A separate record keeps the cooldown after the manual inbox entry is removed.
create table private.beta_reset_delivery (
  actor uuid primary key references auth.users(id) on delete cascade,
  ticket_hash text not null unique check(ticket_hash ~ '^[0-9a-f]{64}$'),
  issued timestamptz not null, claimed timestamptz, accepted timestamptz,
  window_start timestamptz not null, attempts int not null check(attempts between 1 and 3)
);
alter table private.beta_reset_delivery enable row level security;
revoke all on private.beta_reset_delivery from public,anon,authenticated,service_role;

create function public.queue_beta_email(p_email text,p_digest text) returns boolean
language plpgsql security definer set search_path='' as $$
declare a uuid; ts timestamptz:=clock_timestamp();
begin
  select u.id into a from private.beta_roster r join auth.users u on lower(u.email)=r.address
    where r.number>0 and r.address=lower(btrim(p_email)) and u.email_confirmed_at is not null
      and (r.account_id is null or r.account_id=u.id);
  if not found then return false; end if;
  insert into private.beta_reset_delivery as d(actor,ticket_hash,issued,window_start,attempts)
    values(a,p_digest,ts,ts,1)
    on conflict(actor) do update set ticket_hash=p_digest,issued=ts,claimed=null,accepted=null,
      window_start=case when d.window_start<=ts-interval '1 hour' then ts else d.window_start end,
      attempts=case when d.window_start<=ts-interval '1 hour' then 1 else d.attempts+1 end
    where d.issued<=ts-interval '5 minutes' and (d.window_start<=ts-interval '1 hour' or d.attempts<3);
  if not found then return false; end if;
  insert into private.beta_reset_requests(actor,requested_at) values(a,ts)
    on conflict(actor) do update set requested_at=excluded.requested_at;
  return true;
end $$;

create function public.take_beta_email(p_digest text) returns text
language sql security definer set search_path='' as $$
  update private.beta_reset_delivery d set claimed=clock_timestamp()
    from auth.users u join private.beta_roster r on lower(u.email)=r.address
    where d.actor=u.id and r.number>0 and u.email_confirmed_at is not null
      and (r.account_id is null or r.account_id=u.id)
      and d.ticket_hash=p_digest and d.claimed is null and d.issued>clock_timestamp()-interval '90 seconds'
      and exists(select from private.beta_reset_requests q where q.actor=d.actor and q.requested_at=d.issued)
  returning r.address
$$;

create function public.accept_beta_email(p_digest text) returns void
language sql security definer set search_path='' as $$
  with sent as (
    update private.beta_reset_delivery set accepted=clock_timestamp()
      where ticket_hash=p_digest and claimed is not null and accepted is null returning actor,issued
  ) delete from private.beta_reset_requests q using sent s
    where q.actor=s.actor and q.requested_at=s.issued
$$;
revoke all on function public.queue_beta_email(text,text), public.take_beta_email(text),
  public.accept_beta_email(text) from public,anon,authenticated;
grant execute on function public.queue_beta_email(text,text), public.take_beta_email(text),
  public.accept_beta_email(text) to service_role;
