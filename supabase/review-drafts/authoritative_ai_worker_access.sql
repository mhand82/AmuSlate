-- NONDEPLOYABLE DEVELOPMENT DRAFT. Requires a dedicated NOLOGIN amuslate_ai_worker role.
begin;

-- A scheduler needs only to know whether it processed a turn. Keep job
-- identities, command details, retry receipts and all DML inside the boundary.
create function private.poll_authoritative_ai_worker()
returns boolean
language sql volatile security definer set search_path=''
as $worker$
  select private.process_next_authoritative_ai_turn() is not null
$worker$;

revoke all on function private.poll_authoritative_ai_worker()
  from public,anon,authenticated,service_role;
grant usage on schema private to amuslate_ai_worker;
grant execute on function private.poll_authoritative_ai_worker() to amuslate_ai_worker;
commit;
