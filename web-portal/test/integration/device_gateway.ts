// Mount the pinned Edge handlers on loopback with the same paths the firmware uses.
type Handler = (request: Request) => Promise<Response> | Response;
async function loadHandler(path: string): Promise<Handler> {
  const serve = Deno.serve;
  let handler: Handler | undefined;
  Deno.serve = ((fn: Handler) => { handler = fn; }) as typeof Deno.serve;
  try {
    await import(path);
  } finally {
    Deno.serve = serve;
  }
  if (!handler) throw Error("Missing Edge handler");
  return handler;
}

const pairing = await loadHandler("../../../reference/supabase/functions/device-pairing/index.ts");
const checkin = await loadHandler("../../../reference/supabase/functions/device-check-in/index.ts");
Deno.serve({ hostname: "127.0.0.1", port: 3107 }, request => {
  const path = new URL(request.url).pathname;
  if (path === "/health") return new Response("ready");
  if (path === "/functions/v1/device-pairing") return pairing(request);
  if (path === "/functions/v1/device-check-in") return checkin(request);
  if (path.startsWith("/rest/v1/rpc/") && request.method === "POST") {
    // Forward the caller's bearer. PostgREST performs its normal role and grant checks.
    return fetch(new Request("http://127.0.0.1:3106" + path.slice(8), request));
  }
  return new Response(null, { status: 404 });
});
