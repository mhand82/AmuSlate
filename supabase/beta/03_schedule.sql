create extension if not exists pg_cron;
grant amuslate_ai_worker to postgres;
select cron.schedule('amuslate-beta-ai','30 seconds',
  'set local role amuslate_ai_worker; select private.poll_authoritative_ai_worker();');
