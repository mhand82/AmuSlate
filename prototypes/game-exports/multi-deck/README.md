# Amuslate — Hidden-Information Card & Tile Games (Multi-Deck Mode) Handoff

## Why Standalone `.html` Game Files Are Not Bundled Inside This Archive
In the `Games for Amuslate` notebook, each game thread stores conversation history, specifications, and `v1` baseline confirmations rather than the raw `.html`/`.css`/`.js` file bodies (the web canvas artifacts were generated in separate interactive sessions and downloaded locally to your machine). To avoid substituting fabricated stubs for your finished `v1` builds, this archive packages the authoritative Multi-Deck Mode specification, integration manifest, and exact `v1` game inventory for ChatGPT.

## Included Files
- `HANDOFF_TO_CHATGPT.md` — Architectural & repository integration guide for `mhand82/AmuSlate` (Multi-Deck state separation, Pass-and-Play privacy shields, ESP-NOW 250-byte packet bounds, Supabase optimistic locking, and `/amuslate` microSD layout).
- `multi_deck_games_manifest.json` — Structured JSON catalog of all 11 developed `v1` builds across the 10 Hidden-Information Card & Tile Games.
- `MULTI_DECK_SPEC.md` — Complete 800×480 4-level grayscale E-Ink UI and Multi-Deck Mode rules specification.

## How to Deliver the `.html` Game Files to ChatGPT
1. Locate your locally saved `v1` game files from your Downloads folder:
   - `uno_v1.html`
   - `texas_holdem_v1.html` (and/or `poker_v1.html`)
   - `phase10_v1.html`
   - `blackjack_v1.html`
   - `spades_v1.html`
   - `hearts_v1.html`
   - `scrabble_v1.html`
   - `mahjong_v1.html`
   - `mahjong_match_v1.html`
   - `rummikub_v1.html`
   - `dominoes_v1.html`
2. Upload those `.html` files alongside `Amuslate_MultiDeck_Card_Tile_Handoff.zip` directly in your ChatGPT session (or attach them here in batches if you want them repackaged into a single combined archive).
