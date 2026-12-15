# Amuslate beta multiplayer

## Scope and release boundary

The source of truth for eligibility is the three sections of `web-portal/src/pages/player.html`. All 29 exports keep their existing paths. All 24 two-seat titles use the same service for new online matches, including Connect Four. Existing console and legacy Connect Four sessions keep their original service. The five daily puzzles stay local. Online boards load the library markup and styles with a server-driven adapter. They use a two-seat preset, so offline setup, undo, partnership play and custom rules are unavailable online. The practice bot uses a mix of legal random moves and game-specific heuristics.

| Original export basename | Online game | Rules and completion |
| --- | --- | --- |
| backgammon_v1 | Backgammon | Bar priority, maximum dice use, bearing off 15, single game without doubling |
| checkers_v1 | Checkers | Forced jumps, chained jumps, kings, 80 quiet half-moves draw |
| chess_game | Chess | Standard chess with promotion, checkmate and automatic draws |
| connect_four_v1 | Connect Four | 7 by 6, drop into a column, four in a row or a full board |
| dots_and_boxes_v1 | Dots and Boxes | 4 by 4 boxes, extra move on capture |
| go_v01 | Go | 9 by 9, positional superko, two passes, area score and 6.5 komi, no dead-stone negotiation |
| gomoku_v1 | Gomoku | Freestyle 15 by 15, five or more |
| othello_v1 | Othello | Automatic passes and final majority |
| tictactoe_v1 | Tic-Tac-Toe | Three in a row or full board |
| blackjack_v1 | Blackjack | One hand each against a common dealer standing on 17, compare win, push or loss |
| dominoes_v1 | Dominoes | Double-six draw, empty rack or lowest blocked pip total |
| hearts_v1 | Hearts | Two 13-card hands, no pass, single round, lowest penalties |
| liars_dice_v1 | Liar’s Dice | Five dice each, exact faces, increasing bids and challenges to elimination |
| mahjong_match_v1 | Mahjong Match | Competitive flat layout, free sides, reshuffle on stalls, most pairs |
| mahjong_v01 | Mahjong (Turn-Based) | Two racks, pong and discard claims, four groups with a pair or exhausted wall |
| parcheesi_v1 | Parcheesi | Opposite starts, twin dice, enter on five, captures, four exact home finishes, no bonuses for capture or home |
| phase10_v1 | Phase 10 | Ten phase objectives, wild and skip cards, hits and redeals |
| rummikub_v1 | Rummikub | 30-point opening, jokers score zero on opening, extensions and full table rearrangement |
| scrabble_v1 | Scrabble | English word list, original premium layout, connected words and cross-checks, blank letters, exchange and six scoreless passes |
| snakes_and_ladders_v1 | Snakes and Ladders | Original jump map, exact finish |
| spades_v1 | Spades | Two 13-card hands, individual bids, nil and overtricks, single round |
| texas_holdem_v1 | Texas Hold’em Poker | One heads-up hand, equal antes, fixed unit raises capped at three per street, fold or showdown |
| uno_v1 | UNO | Two seats, draw and pass, reverse skips, wild color and draw penalties |
| yahtzee_v1 | Yahtzee | Three rolls, holds, 13 categories and bonuses |
| crosswords_v1 | Crosswords | Daily Puzzles, excluded |
| solitaire_v1 | Solitaire | Daily Puzzles, excluded |
| sudoku | Sudoku | Daily Puzzles, excluded |
| word_solitaire_v1 | Word Solitaire | Daily Puzzles, excluded |
| wordle_v1 | Wordle | Daily Puzzles, excluded |

## Isolated installation

Use a disposable beta project with the existing beta account schema through migration 12. Apply `supabase/beta/13_online_tables.sql` once, then apply `supabase/beta/unified_tables.sql` once. Preserve the reserved bot identity at roster number -1. The online_table mode prevents the legacy invite RPC from creating unsupported games. The default browser allowlist includes only the protected amuslate-beta and multiplayer-stage aliases on amuslate-preview.pages.dev. For a different installation, set `TABLE_WEB_ORIGIN` to a comma-separated list of exact HTTPS origins. This replaces the defaults. Deploy the `table` function with its directory's Deno imports. Use the project's server-provided service role only inside the function. Keep the existing Cloudflare Access policy in place.

Set `AMUSLATE_PREVIEW_TABLES=1` alongside the existing invite-only build variables and run `node web-portal/build.mjs`. Disabling that flag and rebuilding removes the new UI without removing saved games. No automatic database changes or deployment are part of the website build.

Sign in with two activated, human beta identities. Choose Online matches, a player and a game. Accepting starts a new table immediately. The inviter moves first. Use Resume to reopen a table from another browser. Each browser can opt in to turn notices separately for each account. Polling requires an open page, and the browser can suspend background timers or disallow system notifications. Email, SMS and closed-browser push delivery are outside this implementation.

## Version 1 transport

The Edge endpoint accepts POST requests with the signed-in user's bearer token. It verifies that token against Auth before calling the service-only RPC. The browser never supplies an actor, next seat, board, dice, deck or score. Each caller must be a registered human beta account. A bot game uses the reserved second seat. Only beta labels are returned by the directory. Pending matches cannot be inspected for favorable deals.

* Send `{"action":"list","protocol":2}` for the game directory and the caller's matches.
* Send `invite` with a client-generated UUID in `id`, a `game_slug` from the directory and the recipient's beta label in `player`. Reuse that id for a retry. Use Beta Test Bot for an immediate practice match. The service commits bot replies with the player move.
* Send `message` with the match id, a unique `message_id` UUID and one approved `phrase` (Good move!, Congrats!, Thoughts?). Only participants in active human matches can send. Refresh when last_message changes. Read returns the latest 30 quick replies.
* Use `accept` or `cancel` with the id and current integer `version`. Either seat may cancel a pending match.
* Use `read` with the id for a seat-filtered snapshot. `turn` and `seat` are zero based. A null winner means unfinished and -1 means a draw. `cells` are row-major, with `width` columns. Render action labels and optional cell sequences from the returned `actions`.
* Send `move` with id, version, an exact action id in `command`, and optional text in `input`. For a word, enter a starting cell, H or V, and the word, for example `H8 H CAT`. Lowercase letters use blank tiles. For melds separate tiles with spaces and groups with a slash. Use `forfeit` with id and version to concede.
* Reload on a rejected command or lost response. The database compares participant, status, seat and version in one update. The accepted command and new snapshot commit together. Private history contains timestamps and inputs. Never expose that table to clients.

Future console clients can consume the same projected JSON and submit the same commands. A trusted device-to-account authentication adapter, firmware rendering and hardware tests remain necessary. Existing Connect Four clients retain their original protocol.

## Regressions

Run `npm ci --ignore-scripts` under `supabase/functions/table`, then `node --test test.mjs finish.test.mjs`. PGlite provides a fresh PostgreSQL instance with synthetic identities. Terminal tests use full sequences or targeted end positions. The browser suite uses Playwright, two separate contexts, local Auth fixtures and the real rules and local SQL via a test transport. See `.github/workflows/online-tables.yml` for the build and test commands. The suite does not verify a hosted Edge gateway, physical phone vibration, or a deployed Access policy.
