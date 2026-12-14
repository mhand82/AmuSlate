-- A NULL digest records revocation without retaining a redeemable secret.
-- Both the terminal and portal replace this marker on the next issue.
alter table private.beta_activation alter column digest drop not null;

create function public.round1_invitations(p_action text default 'list',
  p_number int default null, p_address text default null)
returns jsonb language plpgsql security definer set search_path='' as $$
declare
  token text;
  roster jsonb;
begin
  perform private.beta_owner();
  if p_action in ('generate','regenerate','revoke') then
    perform from private.beta_roster r
      where r.number=p_number and r.number between 1 and 4
        and r.address=p_address and r.account_id is null
        and not exists(select from auth.users u where lower(u.email)=r.address)
      for update;
    if not found then raise exception 'reservation_required' using errcode='22023'; end if;

    if p_action='revoke' then
      update private.beta_activation set digest=null
        where number=p_number and address=p_address and digest is not null
          and expires_at>clock_timestamp();
      if not found then raise exception 'no_pending_link' using errcode='22023'; end if;
    else
      if p_action='generate' and exists(select from private.beta_activation
        where number=p_number and address=p_address and digest is not null
          and expires_at>clock_timestamp()) then
        raise exception 'already_pending' using errcode='22023';
      end if;
      token:='v2_'||encode(extensions.gen_random_bytes(32),'hex');
      perform public.issue_beta_activation(p_address,encode(sha256(convert_to(token,'UTF8')),'hex'));
    end if;
  elsif p_action is distinct from 'list' then
    raise exception 'invalid_action' using errcode='22023';
  end if;

  select coalesce(jsonb_agg(jsonb_build_object(
    'number',r.number,'address',r.address,'expires',a.expires_at,
    'status',case
      when r.account_id is not null or exists(select from auth.users u where lower(u.email)=r.address)
        then 'Activated'
      when a.number is null then 'Not issued'
      when a.digest is null then 'Revoked'
      when a.expires_at<=clock_timestamp() then 'Expired'
      else 'Pending' end) order by r.number),'[]') into roster
  from private.beta_roster r left join private.beta_activation a
    on a.number=r.number and a.address=r.address
  where r.number between 1 and 4;
  return jsonb_build_object('testers',roster,'token',token);
end $$;

revoke all on function public.round1_invitations(text,int,text) from public,anon,authenticated,service_role;
grant execute on function public.round1_invitations(text,int,text) to authenticated;
