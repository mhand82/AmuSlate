begin;
do $test$
declare a uuid:=gen_random_uuid(); d uuid:=gen_random_uuid(); token text:=gen_random_uuid()::text;
  request uuid:=gen_random_uuid(); directive uuid; first_result jsonb; replay jsonb;
begin
 insert into auth.users(id,email,email_confirmed_at,is_anonymous) values(a,a||'@example.invalid',now(),false);
 insert into private.beta_roster(number,address) values(10001,a||'@example.invalid');
 perform set_config('request.jwt.claim.sub',a::text,true);
 perform public.register_player_account('Test','Owner','FixtureOwner','username');
 insert into public.devices(id,hardware_uid,friendly_name,owner_id,credential_hash,credential_issued_at)
 values(d,d::text,'Test device',a,encode(extensions.digest(token,'sha256'),'hex'),now());
 perform public.change_my_recovery_control(d,'enable',1);
 perform public.change_my_recovery_control(d,'once',2);
 select location_directive_id into strict directive from public.devices where id=d and request_location_next_wake;
 first_result:=public.record_device_checkin_v2(d,token,request,now(),82,'[]',null,false,directive);
 perform public.change_my_recovery_control(d,'disable',3);
 replay:=public.record_device_checkin_v2(d,token,request,now(),82,'[]',null,false,directive);
 if first_result->'receipt' is distinct from replay->'receipt'
    or replay#>>'{directives,location_tracking_enabled}' is distinct from 'false'
    or replay#>>'{directives,request_location_next_wake}' is distinct from 'false'
    or replay#>>'{directives,location_directive_id}' is not distinct from directive::text
    or (select count(*) from public.device_checkins where device_id=d)<>1
 then raise exception 'recovery replay'; end if;
 begin
   perform public.change_my_recovery_control(d,'enable',3);
   raise exception 'stale version accepted';
 exception when sqlstate 'PT409' then null; end;
 begin
   perform public.record_device_checkin_v2(d,token,request,now(),81,'[]',null,false,directive);
   raise exception 'conflicting retry accepted';
 exception when invalid_parameter_value then null; end;
end $test$;
rollback;
