begin;
-- Non-destructive authorization checks for staging.
do $privileges$
begin
 if exists(select from pg_proc where pronamespace='public'::regnamespace
   and has_function_privilege('anon',oid,'execute')) then raise exception 'anonymous RPC'; end if;
 if exists(select from pg_proc where pronamespace='public'::regnamespace
   and proname in ('submit_move','submit_move_idempotent','quit_match','set_my_human_game_alert')
   and has_function_privilege('authenticated',oid,'execute')) then raise exception 'legacy RPC'; end if;
 if exists(select from information_schema.column_privileges where grantee in ('anon','authenticated')
   and (table_schema='private' or (table_schema='public' and table_name in
   ('matches','match_players','match_messages','match_private_states')))) then raise exception 'table leak'; end if;
 if not has_function_privilege('authenticated','public.apply_authoritative_command(uuid,uuid,int,jsonb)','execute')
   or has_function_privilege('authenticated','private.beta_bot_tick()','execute') then raise exception 'player grants'; end if;
end $privileges$;
set local role authenticated;
do $outsider$
begin
 perform set_config('request.jwt.claim.sub',gen_random_uuid()::text,true);
 if public.get_my_catalog_controls() is not null or public.next_beta_question('browse') is not null
  or public.find_player_by_username('BetaTestBot') is not null then raise exception 'outsider access'; end if;
 begin perform public.set_catalog_game_active('connect_four',false); raise exception 'catalog write'; exception when insufficient_privilege then null; end;
 begin perform public.manage_beta_feedback(); raise exception 'results read'; exception when insufficient_privilege then null; end;
 begin perform public.export_beta_feedback(); raise exception 'csv read'; exception when insufficient_privilege then null; end;
 begin perform public.register_player_account('No','Invitation','Unknown','username'); raise exception 'open registration'; exception when insufficient_privilege then null; end;
 begin perform public.change_my_recovery_control(gen_random_uuid(),'once',1); raise exception 'recovery'; exception when insufficient_privilege then null; end;
end $outsider$;
rollback;
