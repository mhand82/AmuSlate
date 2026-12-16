-- Run in a disposable database after the beta room migration. All writes roll back.
begin;
do $$
declare
 ids uuid[];
 key text := upper(left(replace(gen_random_uuid()::text,'-',''),12));
 host text := key || '0[1,0,"host",0]';
 guest text := key || '1[1,1,"guest",0]';
begin
 select array_agg(account_id order by number) into ids from private.beta_roster
 where number>0 and account_id is not null;
 if coalesce(array_length(ids,1),0)<3 then raise exception 'need three synthetic testers'; end if;
 if has_function_privilege('anon','public.tidebreak_exchange(text)','execute')
    or has_table_privilege('authenticated','private.tidebreak_rooms','select')
    or not has_function_privilege('authenticated','public.tidebreak_exchange(text)','execute')
 then raise exception 'room permissions'; end if;
 perform set_config('request.jwt.claim.sub',ids[1]::text,true);
 if public.tidebreak_exchange(guest) is not null then raise exception 'missing room'; end if;
 if public.tidebreak_exchange(host) is distinct from '' then raise exception 'host setup'; end if;
 if public.tidebreak_exchange(guest) is not null then raise exception 'host took both seats'; end if;
 perform set_config('request.jwt.claim.sub',ids[2]::text,true);
 if public.tidebreak_exchange(guest) is distinct from host then raise exception 'guest sync'; end if;
 perform set_config('request.jwt.claim.sub',ids[3]::text,true);
 if public.tidebreak_exchange(guest) is not null or public.tidebreak_exchange(host) is not null
 then raise exception 'third player admitted'; end if;
 perform set_config('request.jwt.claim.sub',ids[1]::text,true);
 if public.tidebreak_exchange(host) is distinct from guest then raise exception 'host sync'; end if;
 update private.tidebreak_rooms set touched=now()-interval '25 hours' where code=key;
 if public.tidebreak_exchange(host) is not null then raise exception 'expired room'; end if;
end $$;
rollback;
