// Only the two Access-protected aliases serve this client. No wildcard previews.
// A separate installation can override the list with its own exact origins.
const previewOrigins = [
  "https://amuslate-beta.amuslate-preview.pages.dev",
  "https://multiplayer-stage.amuslate-preview.pages.dev",
];

export function tableHeaders(origin, configured) {
  const allowed = configured
    ? configured.split(",").map((value) => value.trim())
    : previewOrigins;
  const headers = new Headers({
    Vary: "Origin",
    "Cache-Control": "no-store",
    "Access-Control-Allow-Headers": "authorization, apikey, content-type",
    "Access-Control-Allow-Methods": "POST, OPTIONS",
  });
  if (origin && origin !== "null" && allowed.includes(origin)) {
    headers.set("Access-Control-Allow-Origin", origin);
  }
  return headers;
}
