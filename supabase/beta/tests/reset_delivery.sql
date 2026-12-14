begin;
do $$
declare a uuid:=gen_random_uuid(); m text:=a||'@example.invalid'; t text:=repeat('a',64); b text:=repeat('b',64);
begin
  insert into auth.users(id,email,email_confirmed_at) values(a,m,now());
  insert into private.beta_roster(number,address,account_id) values(990031,m,a);
  if public.queue_beta_email('unknown@example.invalid',t) then raise exception 'unregistered'; end if;
  if not public.queue_beta_email(m,t) or public.queue_beta_email(m,b) then raise exception 'cooldown'; end if;
  if public.take_beta_email(t) is distinct from m then raise exception 'wrong recipient'; end if;
  if public.take_beta_email(t) is not null then raise exception 'ticket replay'; end if;
  if not exists(select from private.beta_reset_requests where actor=a) then raise exception 'missing fallback'; end if;
  perform public.accept_beta_email(t);
  if exists(select from private.beta_reset_requests where actor=a) then raise exception 'queue not cleared'; end if;
  update private.beta_reset_delivery set issued=now()-interval '6 minutes' where actor=a;
  if not public.queue_beta_email(m,b) then raise exception 'fresh request'; end if;
  perform public.accept_beta_email(t);
  if not exists(select from private.beta_reset_requests where actor=a) then raise exception 'stale receipt'; end if;
  update private.beta_reset_delivery set issued=now()-interval '6 minutes',attempts=3 where actor=a;
  if public.queue_beta_email(m,t) then raise exception 'limit'; end if;
  if has_function_privilege('anon','public.take_beta_email(text)','execute')
    or has_function_privilege('authenticated','public.queue_beta_email(text,text)','execute')
    or has_table_privilege('authenticated','private.beta_reset_delivery','select') then raise exception 'leak'; end if;
end $$;
select 'passed' as checks;
rollback;
