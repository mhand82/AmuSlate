begin;
do $test$
declare a uuid:=gen_random_uuid(); b uuid; m uuid; j jsonb;
begin
 select account_id into strict b from private.beta_roster where number=-1;
 insert into auth.users(id,email,email_confirmed_at,is_anonymous) values(a,a||'@example.invalid',now(),false);
 insert into private.beta_roster(number,address) values(10001,a||'@example.invalid');
 perform set_config('request.jwt.claim.sub',a::text,true);
 perform public.register_player_account('Hidden','Name','DemoTester','first_name');
 m:=(public.create_match(gen_random_uuid(),'connect_four','online',array[b])->>'match_id')::uuid;
 if public.list_my_connect_four_lobbies()#>>'{0,invited_username}' is distinct from 'Beta Test Bot' then raise exception 'lobby'; end if;
 if not private.beta_bot_tick() then raise exception 'invite'; end if;
 perform public.start_authoritative_match(m,gen_random_uuid(),2);
 perform public.apply_authoritative_command(m,gen_random_uuid(),3,'{"column":2}');
 if not private.beta_bot_tick() or private.beta_bot_tick() then raise exception 'bot turn'; end if;
 j:=public.get_authoritative_match(m);
 if j->>'version' is distinct from '5' or j#>>'{seats,1,is_ai}' is distinct from 'true' then raise exception 'bot seat'; end if;
 perform set_config('request.jwt.claim.sub',b::text,true);
 if public.next_beta_question('welcome') is not null or public.get_my_catalog_controls() is not null then raise exception 'bot access'; end if;
 begin perform public.submit_beta_feedback(gen_random_uuid(),'Gameplay',null,'bot',false); raise exception 'bot report'; exception when insufficient_privilege then null; end;
end $test$;
rollback;
