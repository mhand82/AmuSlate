begin;
do $test$
declare a uuid:=gen_random_uuid(); b uuid:=gen_random_uuid(); t uuid; j jsonb; s text;
begin
 insert into auth.users(id,email,email_confirmed_at,is_anonymous) values
 (a,a||'@example.invalid',now(),false),(b,b||'@example.invalid',now(),false);
 insert into private.beta_roster(number,address) values (10001,a||'@example.invalid'),(10002,b||'@example.invalid');
 insert into private.preview_site_owner(account_id) values(b);
 perform set_config('request.jwt.claim.sub',a::text,true);
 perform public.activate_beta_identity();
 begin perform public.export_beta_feedback(); raise exception 'csv leak'; exception when insufficient_privilege then null; end;
 perform public.submit_beta_feedback(gen_random_uuid(),'Gameplay',null,'=2+2',false);
 perform set_config('request.jwt.claim.sub',b::text,true);
 perform public.manage_beta_feedback(20,0);
 perform public.save_beta_question(null,null,'Select','multiple',array['Red','Blue'],'browse','test',true);
 perform set_config('request.jwt.claim.sub',a::text,true);
 t:=(public.next_beta_question('browse','test')->>'token')::uuid;
 begin perform public.answer_beta_question(t,'submit',array['Red','Red']); raise exception 'duplicate votes'; exception when others then if sqlerrm<>'invalid_answer' then raise; end if; end;
 perform public.answer_beta_question(t,'submit',array['Red','Blue'],'Hello, "world"');
 perform set_config('request.jwt.claim.sub',b::text,true);
 j:=public.manage_beta_feedback(p_token=>t);
 s:=public.export_beta_feedback();
 if position('Hello, ""world""' in s)=0 or position('''=2+2' in s)=0 or position(a||'@example.invalid' in s)=0
 or j#>>'{responses,0,reviewed}' is distinct from 'true' then raise exception 'csv output'; end if;
end $test$;
rollback;
