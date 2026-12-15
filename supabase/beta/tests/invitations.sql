begin;
do $$
declare
  owner_id uuid:=gen_random_uuid();
  tester uuid:=gen_random_uuid();
  mail text:=tester||'@example.invalid';
  first_link text;
  replacement text;
  state jsonb;
begin
  insert into private.beta_roster(number,address) values(4,mail),(55,'later@example.invalid');
  insert into auth.users(id,email,email_confirmed_at) values(owner_id,owner_id||'@example.invalid',now());
  if has_function_privilege('anon','public.round1_invitations(text,int,text)','execute')
    or not has_function_privilege('authenticated','public.round1_invitations(text,int,text)','execute')
    then raise exception 'wrong grants'; end if;
  perform set_config('request.jwt.claim.sub',tester::text,true);
  begin perform public.round1_invitations(); raise exception 'status leaked';
  exception when insufficient_privilege then null; end;
  begin perform public.round1_invitations('generate',4,mail); raise exception 'non-owner';
  exception when insufficient_privilege then null; end;
  insert into private.preview_site_owner(account_id) values(owner_id);
  perform set_config('request.jwt.claim.sub',owner_id::text,true);
  state:=public.round1_invitations('send',55,'later@example.invalid');
  if state#>>'{testers,1,status}' is distinct from 'Queued' then raise exception 'not queued'; end if;
  perform public.round1_invitations('revoke',55,'later@example.invalid');
  begin perform public.round1_invitations('generate',4,'wrong@example.invalid'); raise exception 'wrong address';
  exception when raise_exception then
    if sqlerrm not in ('reservation_required','already_active') then raise; end if;
  end;

  state:=public.round1_invitations('generate',4,mail);
  first_link:=state->>'token';
  if first_link is null or first_link !~ '^v2_[0-9a-f]{64}$'
    or (state#>>'{testers,0,expires}')::timestamptz not between now()+interval '47 hours 59 minutes' and clock_timestamp()+interval '48 hours'
    or state#>>'{testers,0,status}' is distinct from 'Pending'
    or public.round1_invitations()->>'token' is not null then raise exception 'issue'; end if;
  replacement:=public.round1_invitations('regenerate',4,mail)->>'token';
  if public.claim_beta_activation(encode(sha256(first_link::bytea),'hex')) is not null then raise exception 'superseded'; end if;
  state:=public.round1_invitations('revoke',4,mail);
  if state#>>'{testers,0,status}' is distinct from 'Revoked'
    or public.claim_beta_activation(encode(sha256(replacement::bytea),'hex')) is not null then raise exception 'revoked'; end if;
  perform public.issue_beta_activation(mail,repeat('a',64));
  update private.beta_activation set expires_at=now() where number=4;
  if public.round1_invitations()#>>'{testers,0,status}' is distinct from 'Expired'
    or public.claim_beta_activation(repeat('a',64)) is not null then raise exception 'expired'; end if;
  replacement:=public.round1_invitations('generate',4,mail)->>'token';
  if public.claim_beta_activation(encode(sha256(replacement::bytea),'hex')) is distinct from mail then raise exception 'claim'; end if;
  if public.claim_beta_activation(encode(sha256(replacement::bytea),'hex')) is not null then raise exception 'replay'; end if;
  insert into auth.users(id,email,email_confirmed_at) values(tester,mail,now());
  if public.round1_invitations()#>>'{testers,0,status}' is distinct from 'Activated' then raise exception 'activation'; end if;
  begin perform public.round1_invitations('regenerate',4,mail); raise exception 'active user';
  exception when raise_exception then
    if sqlerrm not in ('reservation_required','already_active') then raise; end if;
  end;
end $$;
rollback;
