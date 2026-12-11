-- Apply to the isolated beta database after preview_owner_controls.sql.
begin;

create table private.beta_feedback (
  id bigint generated always as identity primary key,
  account_id uuid not null references auth.users(id) on delete cascade,
  request_id uuid not null,
  category text not null check (category in ('Gameplay','Controls and interface','Options and settings',
    'Website design','Account and online play','General comments')),
  game text check (char_length(game) between 1 and 100),
  comment text not null check (char_length(comment) between 1 and 2000),
  follow_up boolean not null,
  submitted_at timestamptz not null default now(),
  unique (account_id, request_id)
);
alter table private.beta_feedback enable row level security;
revoke all on private.beta_feedback from public, anon, authenticated, service_role;

create function public.submit_beta_feedback(
  p_request_id uuid, p_category text, p_game text, p_comment text, p_follow_up boolean
) returns uuid
language plpgsql security definer set search_path='' as $$
declare
  account uuid := auth.uid();
  game_name text := nullif(btrim(p_game), '');
  feedback_text text := regexp_replace(p_comment, '^[[:space:]]+|[[:space:]]+$', '', 'g');
  saved private.beta_feedback%rowtype;
begin
  perform 1 from auth.users where id=account and email_confirmed_at is not null for key share;
  if not found then raise exception 'confirmed_account_required' using errcode='42501'; end if;
  if p_request_id is null or p_category is null or p_category not in ('Gameplay','Controls and interface',
    'Options and settings','Website design','Account and online play','General comments')
    or char_length(game_name) > 100 or feedback_text is null or char_length(feedback_text) not between 1 and 2000
    or p_follow_up is null then
    raise exception 'invalid_feedback' using errcode='22023';
  end if;
  insert into private.beta_feedback (account_id, request_id, category, game, comment, follow_up)
    values (account, p_request_id, p_category, game_name, feedback_text, p_follow_up)
    on conflict (account_id, request_id) do nothing;
  select * into strict saved from private.beta_feedback where account_id=account and request_id=p_request_id;
  if (saved.category,saved.game,saved.comment,saved.follow_up)
    is distinct from (p_category,game_name,feedback_text,p_follow_up) then
    raise exception 'feedback_request_conflict' using errcode='22023';
  end if;
  return saved.request_id;
end $$;

create function public.list_beta_feedback(p_before bigint default null) returns jsonb
language plpgsql stable security definer set search_path='' as $$
begin
  if not exists (select 1 from private.preview_site_owner where account_id=auth.uid()) then
    raise exception 'owner_required' using errcode='42501';
  end if;
  return (
    select coalesce(jsonb_agg(jsonb_build_object(
      'id', f.id::text, 'category', f.category, 'game', f.game,
      'comment', f.comment, 'submitted_at', f.submitted_at,
      'contact', case when f.follow_up then u.email end
    ) order by f.id desc), '[]'::jsonb)
    from (select * from private.beta_feedback where p_before is null or id<p_before order by id desc limit 25) f
    join auth.users u on u.id=f.account_id
  );
end $$;

revoke all on function public.submit_beta_feedback(uuid,text,text,text,boolean), public.list_beta_feedback(bigint)
  from public, anon, service_role;
grant execute on function public.submit_beta_feedback(uuid,text,text,text,boolean), public.list_beta_feedback(bigint)
  to authenticated;
commit;
