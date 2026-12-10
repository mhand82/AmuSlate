# Amuslate website preview

The browser companion lives in `web-portal/`. Player and admin pages share a static layout and a stylesheet. The existing `games/` directory is reserved for browser games that share the firmware game rules and state schema.

Run from the repository root with Node.js and Python 3:

```sh
npm --prefix web-portal run build
python3 -m http.server 8080 --directory web-portal/dist
```

Open [localhost:8080](http://localhost:8080/). Output in `dist/` includes the landing page, player preview, admin preview and local assets. If an authorized Cloudflare account and the Amuslate zone are verified, publish that directory to a free-tier Cloudflare Pages preview and use its generated preview hostname.

The player preview includes a two-player Tic-tac-toe game on one screen. You can edit both practice profiles while playing. Each profile has a first name, last name, username and a display preference. When both players choose the same first name, each appears by their full name. A round reset keeps the current display names. Moves and profile edits live in page memory and are reset on reload.

The practice board uses nine row-major characters (`X`, `O`, or `-` for an empty square), matching the Amuslate Tic-tac-toe backend board representation. The player and admin routes use only local examples. Live accounts, multiplayer and admin tools require authenticated services and server-side authorization.
