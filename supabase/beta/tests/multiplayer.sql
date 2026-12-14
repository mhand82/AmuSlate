begin;
do $test$
declare a uuid:=gen_random_uuid(); b uuid:=gen_random_uuid(); m uuid; k uuid:=gen_random_uuid(); j jsonb;
begin
 insert into auth.users(id,email,email_confirmed_at,is_anonymous) values
 (a,a||'@example.invalid',now(),false),(b,b||'@example.invalid',now(),false);
 insert into private.beta_roster(number,address) values(10001,a||'@example.invalid'),(10002,b||'@example.invalid');
 perform set_config('request.jwt.claim.sub',b::text,true);
 perform public.register_player_account('Private','Name','HiddenB','first_name');
 perform set_config('request.jwt.claim.sub',a::text,true);
 perform public.register_player_account('Other','Name','HiddenA','first_name');
 if public.find_player_by_username('HiddenB') is not null or public.find_player_by_username('BetaUser10002')->>'account_id' is distinct from b::text then raise exception 'directory'; end if;
 m:=(public.create_match(k,'connect_four','online',array[b])->>'match_id')::uuid;
 if m is distinct from (public.create_match(k,'connect_four','online',array[b])->>'match_id')::uuid then raise exception 'duplicate match'; end if;
 perform set_config('request.jwt.claim.sub',b::text,true);
 perform public.accept_match_invitation(m);
 perform set_config('request.jwt.claim.sub',a::text,true);
 perform public.start_authoritative_match(m,gen_random_uuid(),2);
 k:=gen_random_uuid();
 j:=public.apply_authoritative_command(m,k,3,'{"column":3}');
 if j is distinct from public.apply_authoritative_command(m,k,3,'{"column":3}') then raise exception 'duplicate move'; end if;
 j:=public.get_authoritative_match(m);
 if j#>>'{seats,1,display_name}' is distinct from 'Beta User 10002' or j->>'version' is distinct from '4' then raise exception 'snapshot'; end if;
 perform set_config('request.jwt.claim.sub',gen_random_uuid()::text,true);
 begin perform public.get_authoritative_match(m); raise exception 'leak'; exception when insufficient_privilege then null; end;
 perform set_config('request.jwt.claim.sub',b::text,true);
 perform public.quit_authoritative_match(m,gen_random_uuid(),4);
 if not private.poll_authoritative_ai_worker() or private.poll_authoritative_ai_worker() then raise exception 'queue'; end if;
 perform set_config('request.jwt.claim.sub',a::text,true);
 j:=public.get_authoritative_match(m);
 if j#>>'{seats,1,display_name}' is distinct from 'Beta Test Bot' or j->>'version' is distinct from '6' then raise exception 'AI snapshot'; end if;
end $test$;
rollback;
