import { serve } from "./service.mjs";
import { tableHeaders } from "./origins.mjs";
const url = Deno.env.get("SUPABASE_URL")!;
const key = Deno.env.get("SUPABASE_SERVICE_ROLE_KEY")!;
const origins = Deno.env.get("TABLE_WEB_ORIGIN");
Deno.serve(async (req) => {
  const origin = req.headers.get("Origin");
  const headers = tableHeaders(origin, origins);
  // Native clients have no Origin. Every POST still requires verified Auth.
  if (origin !== null && !headers.has("Access-Control-Allow-Origin")) {
    return new Response(null, { status: 403, headers });
  }
  if (req.method === "OPTIONS") return new Response(null, { headers });
  const auth = req.headers.get("Authorization");
  if (req.method !== "POST" || !auth?.startsWith("Bearer "))
    return new Response(null, { headers, status: 401 });
  try {
    const user = await fetch(url + "/auth/v1/user", {
      headers: { apikey: key, Authorization: auth },
      redirect: "error",
    });
    if (!user.ok) return new Response(null, { headers, status: 401 });
    const { id } = await user.json();
    const body = await req.text();
    if (body.length > 1024) throw Error();
    const data = await serve(
      id,
      JSON.parse(body),
      async (actor: string, request: unknown) => {
        const res = await fetch(url + "/rest/v1/rpc/online_table_rpc", {
          method: "POST",
          redirect: "error",
          headers: {
            apikey: key,
            Authorization: "Bearer " + key,
            "Content-Type": "application/json",
          },
          body: JSON.stringify({ actor, request }),
        });
        if (!res.ok) throw Error();
        return res.json();
      },
    );
    return Response.json(data, { headers });
  } catch {
    return Response.json(
      { error: "Request rejected. Refresh the match." },
      { headers, status: 409 },
    );
  }
});
