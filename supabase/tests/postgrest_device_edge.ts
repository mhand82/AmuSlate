// Local boundary fixture. The SDK sends real requests to the isolated
// PostgREST instance. Only the Supabase gateway path prefix is translated.
const base = new URL(Deno.env.get("AMUSLATE_TEST_POSTGREST_URL") ?? "");
if (base.origin !== "http://127.0.0.1:3106") throw new Error("Use the isolated PostgREST test endpoint");

type Handler = (request: Request) => Response | Promise<Response>;
type Fixture = { endpoint: "device-pairing" | "device-check-in"; body: unknown; deviceToken?: string };
const fixture: Fixture = await new Response(Deno.stdin.readable).json();
const serve = Deno.serve;
let handler: Handler | undefined;
Deno.serve = ((callback: Handler) => {
  handler = callback;
}) as unknown as typeof Deno.serve;
try {
  if (fixture.endpoint === "device-pairing") await import("../functions/device-pairing/index.ts");
  else if (fixture.endpoint === "device-check-in") await import("../functions/device-check-in/index.ts");
  else throw new Error("Unexpected Edge fixture");
} finally {
  Deno.serve = serve;
}
if (!handler) throw new Error("Edge function did not register a handler");

const networkFetch = globalThis.fetch;
globalThis.fetch = (input, init) => {
  const url = new URL(input instanceof Request ? input.url : input);
  if (url.origin !== base.origin || !url.pathname.startsWith("/rest/v1/rpc/")) {
    throw new Error("Test attempted a request outside isolated PostgREST");
  }
  const route = url.pathname.slice("/rest/v1".length) + url.search;
  return networkFetch(new URL(route, base), { ...init, redirect: "error" });
};
try {
  const headers: Record<string, string> = { "Content-Type": "application/json" };
  if (fixture.deviceToken) headers["x-device-token"] = fixture.deviceToken;
  const response = await handler(new Request(`https://fixture.invalid/${fixture.endpoint}`, {
    method: "POST", headers, body: JSON.stringify(fixture.body),
  }));
  console.log(JSON.stringify({ status: response.status, body: await response.json() }));
} finally {
  globalThis.fetch = networkFetch;
}
