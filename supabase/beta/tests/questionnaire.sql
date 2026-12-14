-- Empty beta fixture only. Run before reserving accounts.
begin;
do $test$
declare a uuid:=gen_random_uuid(); b uuid:=gen_random_uuid(); bot uuid:=gen_random_uuid(); t uuid; j jsonb;
begin
  insert into auth.users(id,email,email_confirmed_at,is_anonymous) values
    (a,a||'@example.invalid',now(),false),(b,b||'@example.invalid',now(),false),(bot,bot||'@example.invalid',now(),false);
  insert into private.beta_roster(number,address) values(10001,a||'@example.invalid'),(10002,b||'@example.invalid'),(-1,bot||'@example.invalid');
  insert into private.preview_site_owner(account_id) values(b);
  perform set_config('request.jwt.claim.sub',a::text,true);
  perform public.activate_beta_identity();
  if has_function_privilege('anon','public.next_beta_question(text,text)','execute') or
    has_table_privilege('authenticated','private.beta_prompts','select') then raise exception 'grant leak'; end if;
  begin perform public.manage_beta_feedback(); raise exception 'owner leak'; exception when insufficient_privilege then null; end;
  t:=(public.next_beta_question('welcome')->>'token')::uuid;
  if t is null or public.next_beta_question('welcome') is not null then raise exception 'cooldown'; end if;
  perform public.answer_beta_question(t,'submit',array['4'],'test');
  perform public.answer_beta_question(t,'submit',array['4'],'test');
  begin perform public.answer_beta_question(t,'submit',array['3']); raise exception 'duplicate'; exception when others then if sqlerrm<>'response_conflict' then raise; end if; end;
  perform set_config('request.jwt.claim.sub',bot::text,true);
  perform public.activate_beta_identity();
  if public.next_beta_question('welcome') is not null then raise exception 'bot'; end if;
  perform set_config('request.jwt.claim.sub',b::text,true);
  perform public.activate_beta_identity();
  begin perform public.answer_beta_question(t,'skip'); raise exception 'cross user'; exception when insufficient_privilege then null; end;
  j:=public.manage_beta_feedback(p_minutes=>0,p_token=>t);
  if jsonb_array_length(j->'questions')<>24 or j#>>'{questions,0,average}' is distinct from '4.00' or j#>>'{questions,0,percentages,4}' is distinct from '100.00' then raise exception 'stats'; end if;
  perform public.save_beta_question(1,1,'Pick','ab',array['A','B'],'welcome',null,true);
  perform set_config('request.jwt.claim.sub',a::text,true);
  perform public.answer_beta_question((public.next_beta_question('welcome')->>'token')::uuid,'later');
  perform public.answer_beta_question((public.next_beta_question('welcome')->>'token')::uuid,'skip');
  if public.next_beta_question('browse') is not null then raise exception 'cap'; end if;
end $test$;
rollback;
