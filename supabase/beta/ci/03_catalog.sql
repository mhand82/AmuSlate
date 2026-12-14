-- Isolated preview only. Assignment of the site owner is a trusted database operation.
begin;
create table private.preview_site_owner (
  singleton boolean primary key default true check(singleton),
  account_id uuid not null unique references auth.users(id) on delete cascade
);
alter table private.preview_site_owner enable row level security;
revoke all on private.preview_site_owner from public,anon,authenticated,service_role;
revoke insert,update,delete,truncate on public.games from public,anon,authenticated;
create function public.get_my_catalog_controls() returns jsonb
language sql stable security definer set search_path='' as $$
  select case when exists(select 1 from private.preview_site_owner where account_id=auth.uid())
    then (select coalesce(jsonb_agg(jsonb_build_object('id',id,'title',title,'active',is_active)
      order by title,id),'[]'::jsonb) from public.games) end
$$;
create function public.set_catalog_game_active(p_game_id text,p_active boolean) returns boolean
language plpgsql security definer set search_path='' as $$
begin
  perform 1 from private.preview_site_owner where account_id=auth.uid() for share;
  if not found then raise exception 'owner_required' using errcode='42501'; end if;
  if p_active is null then raise exception 'invalid_availability' using errcode='22023'; end if;
  update public.games set is_active=p_active where id=p_game_id;
  if not found then raise exception 'unknown_game' using errcode='22023'; end if;
  return p_active;
end $$;

revoke all on function public.get_my_catalog_controls(),public.set_catalog_game_active(text,boolean) from public,anon,service_role;
grant execute on function public.get_my_catalog_controls(),public.set_catalog_game_active(text,boolean) to authenticated;
commit;
