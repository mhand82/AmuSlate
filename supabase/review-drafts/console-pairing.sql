create schema if not exists amuslate_pairing;
revoke all on schema amuslate_pairing from public;

create table if not exists amuslate_pairing.requests (
  code text primary key check (code ~ '^[0-9A-F]{10}$'),
  secret_hash text unique not null check (secret_hash ~ '^[0-9a-f]{64}$'),
  expires_at timestamptz not null default now() + interval '5 minutes',
  ciphertext text check (length(ciphertext) <= 4096)
);
alter table amuslate_pairing.requests enable row level security;
revoke all on amuslate_pairing.requests from public, anon, authenticated;
grant usage on schema amuslate_pairing to service_role;
grant select, insert, update, delete on amuslate_pairing.requests to service_role;

create or replace function public.amuslate_pair_start(p_hash text)
returns text language plpgsql set search_path = '' as $$
declare v_code text;
begin
  -- Serialize admission to keep the staging queue bounded under concurrency.
  lock table amuslate_pairing.requests in share row exclusive mode;
  delete from amuslate_pairing.requests where expires_at <= now();
  select code into v_code from amuslate_pairing.requests where secret_hash = p_hash;
  if found then return v_code; end if;
  if (select count(*) from amuslate_pairing.requests) >= 64 then return null; end if;
  insert into amuslate_pairing.requests(code, secret_hash)
  values (upper(substr(replace(gen_random_uuid()::text, '-', ''), 1, 10)), p_hash)
  returning code into v_code;
  return v_code;
end;
$$;

create or replace function public.amuslate_pair_approve(p_code text, p_ciphertext text)
returns boolean language sql set search_path = '' as $$
  with approved as (
    update amuslate_pairing.requests set ciphertext = p_ciphertext
     where code = p_code and expires_at > now() and ciphertext is null
    returning 1
  )
  select exists(select 1 from approved);
$$;

create or replace function public.amuslate_pair_redeem(p_hash text)
returns text language sql set search_path = '' as $$
  delete from amuslate_pairing.requests
   where secret_hash = p_hash and expires_at > now() and ciphertext is not null
  returning ciphertext;
$$;

revoke all on function public.amuslate_pair_start(text) from public, anon, authenticated;
revoke all on function public.amuslate_pair_approve(text, text) from public, anon, authenticated;
revoke all on function public.amuslate_pair_redeem(text) from public, anon, authenticated;
grant execute on function public.amuslate_pair_start(text) to service_role;
grant execute on function public.amuslate_pair_approve(text, text) to service_role;
grant execute on function public.amuslate_pair_redeem(text) to service_role;
