-- Reserve a stable human number. No invitation, Auth or Access changes.
create function public.reserve_beta_tester(p_email text) returns text
language plpgsql security definer set search_path='' as $$
declare email_key text:=lower(btrim(p_email)); result text;
begin
  perform private.beta_owner();
  if email_key is null or length(email_key)>254 or email_key !~ '^[^@[:space:]]+@[^@[:space:]]+[.][^@[:space:]]+$'
    then raise exception 'invalid_email' using errcode='22023'; end if;
  lock table private.beta_roster in share row exclusive mode;
  select label into result from private.beta_roster where address=email_key;
  if found then return result; end if;
  if exists(select from auth.users where lower(email)=email_key) then
    raise exception 'existing_account_requires_review' using errcode='22023';
  end if;
  insert into private.beta_roster(address) values(email_key)
    returning label into result;
  return result;
end $$;
revoke all on function public.reserve_beta_tester(text) from public,anon,service_role;
grant execute on function public.reserve_beta_tester(text) to authenticated;
