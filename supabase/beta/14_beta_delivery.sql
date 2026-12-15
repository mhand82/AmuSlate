-- Owner commands only. The mail processor cannot be reached from the browser.
create table private.beta_delivery (
 number integer primary key references private.beta_roster(number),
 address text not null,
 request_id uuid not null default gen_random_uuid(),
 state text not null check(state in ('Queued','Verifying','Sending','Delivered','Accepted','Review','Cancelled','Removing access','Deactivated')),
 changed timestamptz not null default now()
);
alter table private.beta_delivery enable row level security;
revoke all on private.beta_delivery from public,anon,authenticated,service_role;

create or replace function public.round1_invitations(p_action text default 'list',
 p_number int default null, p_address text default null)
returns jsonb language plpgsql security definer set search_path='' as $$
declare
 token text;
 roster jsonb;
 v_actor uuid;
 stage text;
 pending boolean;
begin
 perform private.beta_owner();
 if p_action is distinct from 'list' then
   perform from private.beta_roster r where r.number=p_number and r.number>0 and r.address=p_address for update;
   if not found then raise exception 'reservation_required'; end if;
   select id into v_actor from auth.users where lower(email)=p_address;
   select state into stage from private.beta_delivery where number=p_number for update;
   if stage in ('Removing access','Deactivated') then raise exception 'disabled'; end if;
   if p_action='deactivate' then
     if v_actor is null or v_actor=auth.uid() or exists(select from private.preview_site_owner where account_id=v_actor)
        or not exists(select from private.beta_roster where number=p_number and account_id=v_actor)
        then raise exception 'active_tester_required'; end if;
     update auth.users set banned_until=now()+interval '100 years' where id=v_actor;
     delete from auth.sessions where user_id=v_actor;
     delete from private.beta_reset_requests where actor=v_actor;
     update private.beta_activation set digest=null where number=p_number;
     insert into private.beta_delivery(number,address,state) values(p_number,p_address,'Removing access')
       on conflict(number) do update set state=excluded.state,address=excluded.address,request_id=gen_random_uuid(),changed=now();
   else
     if v_actor is not null or exists(select from private.beta_roster where number=p_number and account_id is not null)
        then raise exception 'already_active'; end if;
     select exists(select from private.beta_activation where number=p_number and digest is not null and expires_at>now()) into pending;
     if p_action='revoke' then
       update private.beta_activation set digest=null where number=p_number;
       update private.beta_delivery set state='Cancelled',request_id=gen_random_uuid(),changed=now() where number=p_number;
     elsif stage in ('Queued','Verifying','Sending') then raise exception 'already_queued';
     elsif p_action in ('send','resend') then
       if p_action='send' and (pending or stage='Review') then raise exception 'already_pending'; end if;
       if p_action='resend' and not (pending or coalesce(stage='Review',false) or exists(
          select from private.beta_activation where number=p_number and digest is not null)) then raise exception 'no_previous_invite'; end if;
       if p_action='resend' then update private.beta_activation set digest=null where number=p_number; end if;
       insert into private.beta_delivery(number,address,state) values(p_number,p_address,'Queued')
        on conflict(number) do update set state=excluded.state,address=excluded.address,request_id=gen_random_uuid(),changed=now();
     elsif p_action in ('generate','regenerate') then
       if p_action='generate' and pending then raise exception 'already_pending'; end if;
       delete from private.beta_delivery where number=p_number;
       token:='v2_'||encode(extensions.gen_random_bytes(32),'hex');
       perform public.issue_beta_activation(p_address,encode(sha256(convert_to(token,'UTF8')),'hex'));
     else raise exception 'invalid_action'; end if;
   end if;
 end if;
 select coalesce(jsonb_agg(jsonb_build_object(
   'number',r.number,'address',r.address,'expires',case when a.digest is not null then a.expires_at end,
   'delivery',d.state,'status',case
     when d.state in ('Removing access','Deactivated') then d.state
     when r.account_id is not null or exists(select from auth.users u where lower(u.email)=r.address) then 'Activated'
     when d.state='Sending' and d.changed<now()-interval '5 minutes' then 'Review'
     when d.state in ('Queued','Verifying','Sending','Review') then d.state
     when d.state='Cancelled' then 'Revoked'
     when a.number is null then 'Not issued'
     when a.digest is null then 'Revoked'
     when a.expires_at<=clock_timestamp() then 'Expired'
     else 'Pending' end) order by r.number),'[]') into roster
 from private.beta_roster r left join private.beta_activation a on a.number=r.number and a.address=r.address
 left join private.beta_delivery d on d.number=r.number and d.address=r.address where r.number>0;
 return jsonb_build_object('testers',roster,'token',token);
end $$;
revoke all on function public.round1_invitations(text,int,text) from public,anon,authenticated,service_role;
grant execute on function public.round1_invitations(text,int,text) to authenticated;
