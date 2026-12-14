-- Invite-only preview. One atomic update per item preserves other devices' edits.
create table private.beta_round1 (
  actor uuid primary key references auth.users on delete cascade,
  answers jsonb not null default '{}',
  updated_at timestamptz not null default now()
);
alter table private.beta_round1 enable row level security;
revoke all on private.beta_round1 from public,anon,authenticated,service_role;

create function public.beta_round1(p_item text default null, p_value text default null)
returns jsonb language plpgsql security definer set search_path='' as $$
declare a uuid:=auth.uid(); result jsonb;
begin
  if not exists(select from private.beta_roster where account_id=a and number>0)
    then raise exception 'tester_required' using errcode='42501'; end if;
  if p_item is null and p_value is null then
    return coalesce((select answers from private.beta_round1 where actor=a),'{}');
  end if;
  if p_item is null or p_value is null or not (
    (p_item ~ '^c([1-9]|[1-3][0-9]|4[01])$' and p_value in ('','done')) or
    (p_item ~ '^r[1-8]$' and p_value ~ '^[1-5]?$') or
    (p_item ~ '^q([1-9]|10)$' and length(p_value)<=2000)
  ) then raise exception 'invalid_item' using errcode='22023'; end if;
  insert into private.beta_round1 as t(actor,answers)
    values(a,jsonb_build_object(p_item,btrim(p_value)))
    on conflict(actor) do update set answers=t.answers || excluded.answers, updated_at=now()
    returning answers into result;
  return result;
end $$;

create function public.beta_round1_progress() returns jsonb
language plpgsql stable security definer set search_path='' as $$
begin
  perform private.beta_owner();
  return coalesce((select jsonb_agg(jsonb_build_object(
    'label',r.label,'active',r.account_id is not null,'answers',coalesce(t.answers,'{}'),
    'updated',t.updated_at) order by r.number)
    from private.beta_roster r left join private.beta_round1 t on t.actor=r.account_id
    where r.number>0),'[]');
end $$;
revoke all on function public.beta_round1(text,text), public.beta_round1_progress() from public,anon,service_role;
grant execute on function public.beta_round1(text,text), public.beta_round1_progress() to authenticated;

