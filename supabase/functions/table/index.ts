import { serve } from "./service.mjs";
const url = Deno.env.get("SUPABASE_URL")!;
const key = Deno.env.get("SUPABASE_SERVICE_ROLE_KEY")!;
const headers = {
  "Access-Control-Allow-Origin": Deno.env.get("TABLE_WEB_ORIGIN")!,
  "Access-Control-Allow-Headers": "authorization, apikey, content-type",
  "Access-Control-Allow-Methods": "POST, OPTIONS",
  "Cache-Control": "no-store",
};
Deno.serve(async (req) => {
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
