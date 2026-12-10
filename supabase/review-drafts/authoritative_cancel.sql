-- NONDEPLOYABLE DEVELOPMENT DRAFT. Private creator end-for-all only.
-- Self-quit remains gated on safe AI replacement and scheduling.
begin;
create function private.cancel_authoritative_match(p_match_id uuid,p_action_id uuid,p_expected_version integer)
returns jsonb language plpgsql security invoker set search_path='' as $cancel$
declare
  actor uuid := auth.uid();
  m public.matches%rowtype;
  req jsonb;
  receipt private.authoritative_action_receipts%rowtype;
  ack jsonb;
begin
  if actor is null then raise exception 'authentication_required' using errcode='28000'; end if;
  if p_match_id is null or p_action_id is null or p_expected_version is null or p_expected_version<1 then
    raise exception 'invalid_cancel_request' using errcode='22023';
  end if;
  select * into m from public.matches where id=p_match_id for update;
  if not found or m.creator_id is distinct from actor or not exists(
    select 1 from public.match_players where match_id=p_match_id and seat_index=0
      and user_id=actor and status='active' and not is_ai
  ) then raise exception 'match_access_denied' using errcode='42501'; end if;
  if m.engine_id is distinct from 'connect_four' or m.rules_version is distinct from 1 then
    raise exception 'unsupported_engine' using errcode='55000';
  end if;
  req:=jsonb_build_object('kind','cancel','expected_version',p_expected_version);
  select * into receipt from private.authoritative_action_receipts
    where match_id=p_match_id and actor_id=actor and action_id=p_action_id;
  if found then
    if receipt.request_payload is distinct from req then raise exception 'action_id_payload_mismatch' using errcode='22023'; end if;
    return receipt.acknowledgement;
  end if;
  if m.status<>'active' then raise exception 'match_not_active' using errcode='55000'; end if;
  if m.version<>p_expected_version then raise exception 'stale_match_version' using errcode='40001'; end if;
  update public.matches set status='cancelled',active_seat=null,version=version+1,updated_at=now()
    where id=p_match_id returning * into m;
  ack:=jsonb_build_object('match_id',m.id,'action_id',p_action_id,'version',m.version,
    'status',m.status,'active_seat',m.active_seat,'engine_id',m.engine_id,'rules_version',m.rules_version,
    'updated_at',m.updated_at,'action','ended_for_everyone');
  insert into private.authoritative_action_receipts(match_id,actor_id,action_id,request_payload,acknowledgement)
    values(p_match_id,actor,p_action_id,req,ack);
  return ack;
end $cancel$;
revoke all on function private.cancel_authoritative_match(uuid,uuid,integer) from public,anon,authenticated,service_role;
commit;
