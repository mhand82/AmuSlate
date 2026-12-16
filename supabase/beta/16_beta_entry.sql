-- Only the trusted entry function supplies a verified Access email and Auth identity.
create function public.beta_entry(p_email text, p_user uuid, p_session uuid)
returns text language plpgsql security definer set search_path='' as $$
declare
  r private.beta_roster;
  u auth.users;
  stage text;
begin
  select * into r from private.beta_roster where address=p_email and number>=0 for update;
  if not found then return 'blocked'; end if;
  select state into stage from private.beta_delivery where number=r.number;
  if stage in ('Cancelled','Removing access','Deactivated') then return 'blocked'; end if;
  select * into u from auth.users where lower(email)=r.address;
  if not found then
    if r.number=0 or r.account_id is not null or exists(
        select from private.beta_activation where number=r.number and digest is null
    ) then return 'blocked'; end if;
    return 'create';
  end if;
  if u.banned_until>now() or u.deleted_at is not null or u.is_anonymous or u.email_confirmed_at is null
     or (r.account_id is not null and r.account_id<>u.id) then return 'blocked'; end if;
  if p_user is distinct from u.id or not exists(
     select from auth.sessions where user_id=u.id and id=p_session and (not_after is null or not_after>now())
  ) then return 'login'; end if;
  if r.account_id is null then
    update private.beta_roster set account_id=u.id where number=r.number;
    delete from private.beta_activation where number=r.number;
    delete from private.beta_delivery where number=r.number and state in ('Queued','Verifying','Review');
  end if;
  return 'ready';
end $$;
revoke all on function public.beta_entry(text,uuid,uuid) from public,anon,authenticated;
grant execute on function public.beta_entry(text,uuid,uuid) to service_role;
