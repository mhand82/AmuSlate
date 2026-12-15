-- Keep legacy create_match restricted to its supported modes.
insert into public.games(id,title,category,supported_modes,min_players,max_players,is_active) values
('backgammon','Backgammon','grid_strategy',array['online_table'],2,2,true),
('checkers','Checkers','grid_strategy',array['online_table'],2,2,true),
('chess','Chess','grid_strategy',array['online_table'],2,2,true),
('dots_and_boxes','Dots and Boxes','grid_strategy',array['online_table'],2,2,true),
('go','Go','grid_strategy',array['online_table'],2,2,true),
('gomoku','Gomoku','grid_strategy',array['online_table'],2,2,true),
('othello','Othello','grid_strategy',array['online_table'],2,2,true),
('tictactoe','Tic-Tac-Toe','grid_strategy',array['online_table'],2,2,true),
('blackjack','Blackjack','card_tile',array['online_table'],2,2,true),
('dominoes','Dominoes','card_tile',array['online_table'],2,2,true),
('hearts','Hearts','card_tile',array['online_table'],2,2,true),
('liars_dice','Liar’s Dice','track_dice_story',array['online_table'],2,2,true),
('mahjong_match','Mahjong Match','card_tile',array['online_table'],2,2,true),
('mahjong','Mahjong (Turn-Based)','card_tile',array['online_table'],2,2,true),
('parcheesi','Parcheesi','track_dice_story',array['online_table'],2,2,true),
('phase10','Phase 10','card_tile',array['online_table'],2,2,true),
('rummikub','Rummikub','card_tile',array['online_table'],2,2,true),
('scrabble','Scrabble','card_tile',array['online_table'],2,2,true),
('snakes_and_ladders','Snakes and Ladders','track_dice_story',array['online_table'],2,2,true),
('spades','Spades','card_tile',array['online_table'],2,2,true),
('texas_holdem','Texas Hold’em Poker','card_tile',array['online_table'],2,2,true),
('uno','UNO','card_tile',array['online_table'],2,2,true),
('yahtzee','Yahtzee','track_dice_story',array['online_table'],2,2,true)
on conflict(id) do nothing;

create table private.table_replies(
 match_id uuid references private.online_tables(id) on delete cascade,
 sender uuid references auth.users(id) on delete cascade,
 id uuid not null,
 phrase text not null check(phrase in ('Good move!','Congrats!','Thoughts?')),
 sent_at timestamptz not null default clock_timestamp(),
 primary key(match_id,sender,id)
);
alter table private.table_replies enable row level security;
revoke all on private.table_replies from public, anon, authenticated;
create index table_replies_recent on private.table_replies(match_id,sent_at desc);

CREATE OR REPLACE FUNCTION public.online_table_rpc(actor uuid, request jsonb)
 RETURNS jsonb
 LANGUAGE plpgsql
 SECURITY DEFINER
 SET search_path TO ''
AS $function$
declare
 op text:=request->>'op';
 target uuid:=(request->>'id')::uuid;
 opponent uuid;
 m private.online_tables;
begin
 if not exists(select from private.beta_roster r join private.account_details a using(account_id)
    where r.number>=0 and r.account_id=actor) then raise insufficient_privilege; end if;
 if op='catalog' then
   return (select coalesce(jsonb_agg(id),'[]') from public.games where is_active);
 elsif op='message' then
   select * into strict m from private.online_tables where id=target and actor in(first_id,second_id)
     and status='active' for update;
   if exists(select from private.beta_roster where number=-1 and account_id=m.second_id)
     then raise insufficient_privilege; end if;
   if (select count(*) from private.table_replies where sender=actor and match_id=target
       and sent_at>now()-interval '1 minute')>=12 then raise invalid_parameter_value; end if;
   insert into private.table_replies(match_id,sender,id,phrase)
    values(target,actor,(request->>'message_id')::uuid,request->>'phrase') on conflict do nothing;
   return 'true';
 elsif op='list' then
   return (select coalesce(jsonb_agg(to_jsonb(x) order by x.updated_at desc),'[]') from (
    select t.id,t.version,t.status,t.updated_at,t.state->>'game_slug' as game_slug,
      (t.state->>'turn')::int as turn,(t.state->>'winner')::int as winner,
      (actor=t.second_id)::int as seat,r.label as opponent,
      (select max(sent_at) from private.table_replies where match_id=t.id) as last_message
    from private.online_tables t join private.beta_roster r
    on r.account_id=case when actor=t.first_id then t.second_id else t.first_id end
    where actor in (t.first_id,t.second_id) and t.status<>'cancelled'
   ) x);
 elsif op='invite' then
   select r.account_id into strict opponent from private.beta_roster r join private.account_details a using(account_id)
     where (r.number>=0 or (r.number=-1 and request->>'bot'='true')) and r.label=request->>'player' and r.account_id<>actor;
   perform 1 from public.games where id=request->'state'->>'game_slug' and is_active for share;
   if not found
     then raise insufficient_privilege; end if;
   insert into private.online_tables(id,first_id,second_id,status,state)
     values(target,actor,opponent,case when request->>'bot'='true' then 'active' else 'pending' end,request->'state') on conflict(id) do nothing;
   if not exists(select from private.online_tables t where t.id=target and t.first_id=actor and
      t.second_id=opponent and t.state->>'game_slug'=request->'state'->>'game_slug') then raise insufficient_privilege; end if;
   return 'true';
 elsif op='read' then
   select * into strict m from private.online_tables where id=target and actor in(first_id,second_id);
   return jsonb_build_object('bot',exists(select from private.beta_roster where number=-1 and account_id=m.second_id),
    'messages',(select coalesce(jsonb_agg(msg order by msg.sent_at),'[]') from (
      select sender=actor as mine, phrase,sent_at from private.table_replies where match_id=target order by sent_at desc limit 30
    ) msg),'state',m.state,'status',m.status,'version',m.version,'seat',(actor=m.second_id)::int);
 elsif op='commit' then
   update private.online_tables t set version=t.version+1,updated_at=clock_timestamp(),
    state=request->'state',status=request->>'status'
   where t.id=target and actor in(t.first_id,t.second_id) and t.version=(request->>'version')::int
    and t.state->>'game_slug'=request->'state'->>'game_slug'
    and case request->>'action'
     when 'accept' then t.status='pending' and actor=t.second_id
     when 'cancel' then t.status='pending'
     when 'forfeit' then t.status='active'
     when 'move' then t.status='active' and (actor=t.second_id)::int=(t.state->>'turn')::int
     else false end returning * into m;
   if not found then raise serialization_failure; end if;
   insert into private.online_history(match_id,version,seat,command)
   values(target,m.version,(actor=m.second_id)::int,request-'state');
   return 'true';
 end if;
 raise invalid_parameter_value;
end $function$
;
