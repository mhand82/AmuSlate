-- -1 means unlimited. Keep 0 available as the owner's manual pause.
alter table private.beta_limits drop constraint beta_limits_daily_check,
  add constraint beta_limits_daily_check check (daily between -1 and 25),
  alter column daily set default -1, alter column minutes set default 0;
update private.beta_limits set daily=-1, minutes=0 where singleton;

create or replace function public.next_beta_question(p_activity text,p_game text default null) returns jsonb
language plpgsql security definer set search_path='' as $$
declare a uuid:=auth.uid(); q private.beta_questions; lim private.beta_limits; ticket uuid;
begin
  perform from private.beta_roster where account_id=a and number>=0 for update;
  if not found then return null; end if;
  select * into strict lim from private.beta_limits;
  if (lim.daily>=0 and (select count(*) from private.beta_prompts where actor=a and shown>=date_trunc('day',now(),'UTC'))>=lim.daily)
    or (lim.minutes>0 and exists(select from private.beta_prompts where actor=a and shown>now()-make_interval(mins=>lim.minutes)))
    then return null; end if;
  select * into q from (select distinct on(id) * from private.beta_questions order by id,revision desc) v
  where active and activity=p_activity and (game is null or game=p_game)
    and not exists(select from private.beta_prompts h where h.actor=a and h.id=v.id and h.revision=v.revision
      and h.game is not distinct from coalesce(v.game,case when v.activity='after_game' then p_game end)
      and decision in ('submit','skip'))
  order by (select max(h.shown) from private.beta_prompts h where h.actor=a
    and h.id=v.id and h.revision=v.revision and h.game is not distinct from
      coalesce(v.game,case when v.activity='after_game' then p_game end)) nulls first,
    game nulls last,id limit 1;
  if not found then return null; end if;
  -- Reuse a pending ticket across tabs so the same decision cannot be counted twice.
  select h.token into ticket from private.beta_prompts h where h.actor=a
    and h.id=q.id and h.revision=q.revision and h.decision is null
    and h.game is not distinct from coalesce(q.game,case when q.activity='after_game' then p_game end)
    order by h.shown desc limit 1;
  if ticket is null then
  insert into private.beta_prompts(actor,id,revision,game)
    values(a,q.id,q.revision,coalesce(q.game,case when q.activity='after_game' then p_game end)) returning token into ticket;
  end if;
  return to_jsonb(q)||jsonb_build_object('token',ticket,'notice',
    'The administrator can identify your responses. Other testers cannot see them.');
end $$;
