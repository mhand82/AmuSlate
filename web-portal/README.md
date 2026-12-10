# Amuslate public website

The site includes the Amuslate homepage, two-player Tic-tac-toe, Getting started, and Support. The public site is separate from the authenticated device setup pages in `web/`.

Run these commands from the repository root to build, test, and preview locally.

```sh
npm --prefix web-portal test
python3 -m http.server 8080 --bind 127.0.0.1 --directory web-portal/dist
```

Open [localhost:8080](http://localhost:8080/). The generated site and its assets live in `dist/`. The sample admin page remains a direct-link-only development page with search indexing disabled.

Players share a screen and can choose sample names, first names, or usernames. When both players use the same first name, the table shows their full names. Resetting the board keeps the names. Reloading the page resets the board and both profiles. The practice board uses nine row-major characters (`X`, `O`, or `-` for an empty square), matching the Tic-tac-toe backend board format.

Support links to the public AmuSlate issue tracker. Keep credentials and private information out of public reports.
