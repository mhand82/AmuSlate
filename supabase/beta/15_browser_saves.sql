-- Local games are private to the signed-in account. Online matches use their own tables.
create table private.browser_saves (
  actor uuid not null references auth.users(id) on delete cascade,
  game_id text not null check(game_id in ('sudoku','blackjack_v1','dominoes_v1','hearts_v1','liars_dice_v1','mahjong_match_v1','mahjong_v01','parcheesi_v1','phase10_v1','rummikub_v1','scrabble_v1','snakes_and_ladders_v1','spades_v1','texas_holdem_v1','uno_v1','yahtzee_v1','crosswords_v1','solitaire_v1','wordle_v1','word_solitaire_v1','backgammon_v1','checkers_v1','chess_game','connect_four_v1','dots_and_boxes_v1','gomoku_v1','go_v01','othello_v1','tictactoe_v1')),
  revision integer not null check(revision>0),
  action_id uuid not null,
  state jsonb not null,
  updated_at timestamptz not null default clock_timestamp(),
  primary key(actor,game_id)
);
alter table private.browser_saves enable row level security;
revoke all on private.browser_saves from public,anon,authenticated,service_role;

create function private.save_actor() returns uuid
language plpgsql stable security definer set search_path='' as $$
declare who uuid:=auth.uid();
begin
  if who is null or not exists(select from auth.users u where u.id=who
    and (u.banned_until is null or u.banned_until<=now())
    and (exists(select from private.beta_roster where account_id=who and number>0)
      or exists(select from private.preview_site_owner where account_id=who))) then
    raise insufficient_privilege; end if;
  return who;
end $$;
revoke all on function private.save_actor() from public,anon,authenticated,service_role;

create function public.list_my_browser_saves() returns jsonb
language sql stable security definer set search_path='' as $$
 select coalesce(jsonb_agg(jsonb_build_object('game_id',game_id,'revision',revision,
   'updated_at',updated_at,'ended',state->'ended') order by updated_at desc),'[]'::jsonb)
 from private.browser_saves where actor=private.save_actor()
$$;

create function public.get_my_cloud_checkpoint(p_game_id text) returns jsonb
language sql stable security definer set search_path='' as $$
 select jsonb_build_object('game_id',p_game_id,'revision',coalesce(s.revision,0),
    'schema_version',case when s.revision is not null then 2 end,'action_id',s.action_id,
    'updated_at',s.updated_at,'state',s.state)
 from (select private.save_actor() as who) a left join private.browser_saves s
 on s.actor=a.who and s.game_id=p_game_id
$$;

create function public.write_my_cloud_checkpoint(p_game_id text,p_action_id uuid,
 p_expected_revision integer,p_schema_version integer,p_state jsonb) returns jsonb
language plpgsql security definer set search_path='' as $$
declare who uuid:=private.save_actor(); saved private.browser_saves;
begin
 if p_schema_version is distinct from 2 or p_action_id is null or p_expected_revision is null
  or p_expected_revision<0 or p_state->>'format' is distinct from 'browser-v1'
  or jsonb_typeof(p_state->'ended') is distinct from 'boolean'
  or jsonb_typeof(p_state->'body') is distinct from 'string'
  or octet_length(p_state::text)>262144 or length(p_state->>'body')<12 then
   raise invalid_parameter_value; end if;
 perform pg_advisory_xact_lock(hashtextextended(who::text||p_game_id,0));
 select * into saved from private.browser_saves where actor=who and game_id=p_game_id;
 if saved.action_id=p_action_id and saved.state=p_state and saved.revision=p_expected_revision+1 then
   null; -- response was lost after commit
 elsif coalesce(saved.revision,0)<>p_expected_revision or saved.action_id=p_action_id then
   raise exception 'newer_save' using errcode='PT409';
 else
   insert into private.browser_saves(actor,game_id,revision,action_id,state)
   values(who,p_game_id,p_expected_revision+1,p_action_id,p_state)
   on conflict(actor,game_id) do update set revision=excluded.revision,
    action_id=excluded.action_id,state=excluded.state,updated_at=excluded.updated_at
   returning * into saved;
 end if;
 return jsonb_build_object('action_id',saved.action_id,'game_id',saved.game_id,
   'revision',saved.revision,'updated_at',saved.updated_at);
end $$;
revoke all on function public.get_my_cloud_checkpoint(text),public.list_my_browser_saves(),
 public.write_my_cloud_checkpoint(text,uuid,integer,integer,jsonb) from public,anon,service_role;
grant execute on function public.get_my_cloud_checkpoint(text),public.list_my_browser_saves(),
 public.write_my_cloud_checkpoint(text,uuid,integer,integer,jsonb) to authenticated;
