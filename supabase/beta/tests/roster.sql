begin;
-- Transactional RESTART isolates nextval from the real numbering sequence.
alter table private.beta_roster alter column number restart with 10010;
do $test$
declare actor uuid:=gen_random_uuid(); addr text:=actor||'@example.invalid'; result text;
begin
 insert into auth.users(id,email,email_confirmed_at,is_anonymous) values(actor,actor||'-owner@example.invalid',now(),false);
 perform set_config('request.jwt.claim.sub',actor::text,true);
 begin perform public.reserve_beta_tester(addr); raise exception 'tester access'; exception when insufficient_privilege then null; end;
 insert into private.preview_site_owner(account_id) values(actor);
 if has_function_privilege('anon','public.reserve_beta_tester(text)','execute') then raise exception 'anonymous access'; end if;
 result:=public.reserve_beta_tester(addr);
 if result is distinct from public.reserve_beta_tester(upper(addr)) or result !~ '^Beta User [0-9]+$'
   or exists(select from private.beta_roster where address=addr and account_id is not null)
 then raise exception 'reservation mismatch'; end if;
end $test$;
rollback;
