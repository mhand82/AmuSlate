-- NONDEPLOYABLE DEVELOPMENT DRAFT. Internal lifecycle boundary only.
-- Apply after match_engine_pin.sql. No public start, move or quit RPC added.
begin;
alter table public.matches alter column active_seat drop not null;
alter table public.matches add constraint legacy_match_active_seat_required
  check (engine_id is not null or active_seat is not null);

create function private.enforce_match_lifecycle()
returns trigger language plpgsql security invoker set search_path='' as $lifecycle$
declare
  canonical jsonb;
  expected_state jsonb;
begin
  if new.engine_id is null then return new; end if;
  -- The existing pin trigger separately validates initial activation and pin identity.
  canonical := private.connect_four_v1_replay(new.public_state->'history');
  if canonical is distinct from new.public_state then
    raise exception 'noncanonical_match_state' using errcode='55000';
  end if;
  if new.status='active' then
    if canonical->>'outcome' <> 'playing'
       or new.active_seat is distinct from (canonical->>'next_seat')::integer then
      raise exception 'invalid_active_turn' using errcode='55000';
    end if;
  elsif new.status='completed' then
    if canonical->>'outcome' not in ('win','draw') or new.active_seat is not null then
      raise exception 'invalid_completed_match' using errcode='55000';
    end if;
  elsif new.status='cancelled' then
    if canonical->>'outcome' <> 'playing' or new.active_seat is not null then
      raise exception 'invalid_cancelled_match' using errcode='55000';
    end if;
  else
    raise exception 'invalid_pinned_status' using errcode='55000';
  end if;

  if old.engine_id is null then return new; end if;
  if new.creator_id is distinct from old.creator_id then
    raise exception 'immutable_match_creator' using errcode='55000';
  end if;
  -- Metadata-only updates may not advance the game version. Terminal state is
  -- frozen; neither an old acknowledgement nor an owner fixture may restart it.
  if new.status is not distinct from old.status
     and new.public_state is not distinct from old.public_state
     and new.active_seat is not distinct from old.active_seat
     and new.version is not distinct from old.version then
    return new;
  end if;
  if old.status <> 'active' or new.version is distinct from old.version+1 then
    raise exception 'invalid_lifecycle_transition' using errcode='55000';
  end if;
  if new.status='cancelled' then
    if new.public_state is distinct from old.public_state then
      raise exception 'cancellation_changed_board' using errcode='55000';
    end if;
    return new;
  end if;
  -- A playing/completed transition must be exactly one legal move from the
  -- prior state, not a different canonical history or a multi-move jump.
  expected_state := private.connect_four_v1_apply(old.public_state,old.active_seat,
    jsonb_build_object('column',new.public_state->'history'->-1));
  if expected_state is distinct from new.public_state then
    raise exception 'invalid_match_history_transition' using errcode='55000';
  end if;
  return new;
end $lifecycle$;
revoke all on function private.enforce_match_lifecycle() from public,anon,authenticated,service_role;
create trigger enforce_match_lifecycle before update on public.matches
for each row execute function private.enforce_match_lifecycle();
commit;
