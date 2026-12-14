begin;
do $test$
declare a uuid:=gen_random_uuid(); b uuid:=gen_random_uuid(); m uuid; result jsonb;
begin
 if has_function_privilege('anon','public.beta_lobby_overview()','execute') then raise exception 'anonymous access'; end if;
 perform set_config('request.jwt.claim.sub',a::text,true);
 begin perform public.beta_lobby_overview(); raise exception 'unregistered actor'; exception when insufficient_privilege then null; end;
 insert into auth.users(id,email,email_confirmed_at,is_anonymous) values
 (a,a||'@example.invalid',now(),false),(b,b||'@example.invalid',now(),false);
 insert into private.beta_roster(number,address) values(20001,a||'@example.invalid'),(20002,b||'@example.invalid');
 perform public.register_player_account('Private','Name','HiddenA','first_name');
 perform set_config('request.jwt.claim.sub',b::text,true);
 perform public.register_player_account('Private','Name','HiddenB','first_name');
 perform set_config('request.jwt.claim.sub',a::text,true);
 result:=public.beta_lobby_overview();
 if not (result->'players' ? 'Beta User 20002') or result->'players' ?| array['Beta User 20001','Beta Test Bot']
   or result::text ~ '(@|Hidden|Private)' or not (result->'games' ? 'connect_four') then raise exception 'unsafe picker'; end if;
 m:=(public.create_match(gen_random_uuid(),'connect_four','online',array[b])->>'match_id')::uuid;
 perform set_config('request.jwt.claim.sub',b::text,true);
 if public.beta_lobby_overview()#>>'{updates,0,kind}' is distinct from 'invitation' then raise exception 'invite notice'; end if;
 perform public.accept_match_invitation(m);
 perform set_config('request.jwt.claim.sub',a::text,true);
 if public.beta_lobby_overview()#>>'{updates,0,kind}' is distinct from 'accepted' then raise exception 'accepted notice'; end if;
 perform public.start_authoritative_match(m,gen_random_uuid(),2);
 if public.beta_lobby_overview()#>>'{updates,0,kind}' is distinct from 'start' then raise exception 'first turn'; end if;
 perform public.apply_authoritative_command(m,gen_random_uuid(),3,'{"column":3}');
 if jsonb_array_length(public.beta_lobby_overview()->'updates')<>0 then raise exception 'wrong turn'; end if;
 perform set_config('request.jwt.claim.sub',b::text,true);
 if public.beta_lobby_overview()#>>'{updates,0,kind}' is distinct from 'move' then raise exception 'move notice'; end if;
end $test$;
rollback;