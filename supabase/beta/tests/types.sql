begin;
-- Independent of the seeded questionnaire. All changes roll back.
do $types$
declare a uuid:=gen_random_uuid(); owner_id uuid:=gen_random_uuid();
  kind_name text; question jsonb; ticket jsonb; selected text[]; options text[]; qid int;
begin
 insert into auth.users(id,email,email_confirmed_at,is_anonymous) values
  (a,a||'@example.invalid',now(),false),(owner_id,owner_id||'@example.invalid',now(),false);
 insert into private.beta_roster(number,address) values (10001,a||'@example.invalid');
 insert into private.preview_site_owner(account_id) values(owner_id);
 perform set_config('request.jwt.claim.sub',a::text,true);
 perform public.activate_beta_identity();
 begin
   perform public.save_beta_question(null,null,'Unauthorized','written','{}','browse',null,true);
   raise exception 'question editor leak';
 exception when insufficient_privilege then null; end;
 perform set_config('request.jwt.claim.sub',owner_id::text,true);
 perform public.manage_beta_feedback(20,0);
 foreach kind_name in array array['rating','yes_no','single','multiple','ab','written'] loop
   options:=array['One','Two'];
   selected:=case kind_name when 'rating' then array['5'] when 'yes_no' then array['No']
    when 'multiple' then options when 'written' then '{}'::text[] else array['One'] end;
   question:=public.save_beta_question(null,null,'Test '||kind_name,kind_name,options,'browse','fixture',true);
   qid:=(question->>'id')::int;
   perform set_config('request.jwt.claim.sub',a::text,true);
   ticket:=public.next_beta_question('browse','fixture');
   if ticket->>'id' is distinct from qid::text then raise exception 'game targeting'; end if;
   begin
     perform public.answer_beta_question((ticket->>'token')::uuid,'submit',array['invalid']);
     raise exception 'unexpected answer accepted';
   exception when others then if sqlerrm<>'invalid_answer' then raise; end if; end;
   perform public.answer_beta_question((ticket->>'token')::uuid,'submit',selected,'Optional note');
   perform set_config('request.jwt.claim.sub',owner_id::text,true);
   perform public.save_beta_question(qid,1,'Retired',kind_name,options,'browse','fixture',false);
   begin
     perform public.save_beta_question(qid,1,'Stale',kind_name,options,'browse','fixture',true);
     raise exception 'lost update';
   exception when others then if sqlerrm<>'stale_revision' then raise; end if; end;
 end loop;
 perform set_config('request.jwt.claim.sub',a::text,true);
 if (public.next_beta_question('browse','fixture')->>'id')::int>=qid-5 then raise exception 'retired prompt'; end if;
 if (select count(*) from private.beta_prompts where actor=a and decision='submit' and revision=1)<>6 then raise exception 'lost history'; end if;
end $types$;
rollback;
