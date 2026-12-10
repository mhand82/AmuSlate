# Amuslate website preview

The browser companion lives in `web-portal/`. Player and admin pages share a static layout and a stylesheet. The existing `games/` directory is reserved for browser games that share the firmware game rules and state schema.

Run from the repository root with Node.js and Python 3:

```sh
npm --prefix web-portal run build
python3 -m http.server 8080 --directory web-portal/dist
```

Open [localhost:8080](http://localhost:8080/). Output in `dist/` includes the landing page, player preview, admin preview and local assets. If an authorized Cloudflare account and the Amuslate zone are verified, publish that directory to a free-tier Cloudflare Pages preview and use its generated preview hostname.

The player page uses fixed fictional names and offers only a temporary display choice. A future profile needs first name, last name, username and a first-name or username preference. When multiple players at the same table display the same first name, each affected player displays their full name. The admin and player routes are public previews. Connect future account, device and game features to authenticated services with server-side authorization before they expose any real records.
