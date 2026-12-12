const encoder = new TextEncoder();
const decoder = new TextDecoder();
const projectUrl = Deno.env.get("SUPABASE_URL") ?? "";
const serviceKey = Deno.env.get("SUPABASE_SERVICE_ROLE_KEY") ?? "";
const publishableKeys = Object.values(
  JSON.parse(Deno.env.get("SUPABASE_PUBLISHABLE_KEYS") ?? "{}"),
);
const headers = {
  "Access-Control-Allow-Origin": "*",
  "Access-Control-Allow-Headers": "apikey, authorization, content-type",
  "Access-Control-Allow-Methods": "POST, OPTIONS",
  "Cache-Control": "no-store",
};

function reply(body: unknown, status = 200) {
  return Response.json(body, { status, headers });
}

async function rpc(name: string, parameters: object) {
  const response = await fetch(`${projectUrl}/rest/v1/rpc/amuslate_pair_${name}`, {
    method: "POST",
    headers: { apikey: serviceKey, Authorization: `Bearer ${serviceKey}`, "Content-Type": "application/json" },
    body: JSON.stringify(parameters),
  });
  if (!response.ok) throw new Error("Pairing storage unavailable");
  return await response.json();
}

async function hashSecret(secret: string) {
  const hash = await crypto.subtle.digest("SHA-256", encoder.encode(secret));
  return Array.from(new Uint8Array(hash), (byte) => byte.toString(16).padStart(2, "0")).join("");
}

async function storageKey() {
  const seed = await crypto.subtle.importKey("raw", encoder.encode(serviceKey), "HKDF", false, ["deriveKey"]);
  return crypto.subtle.deriveKey({
    name: "HKDF", hash: "SHA-256", salt: encoder.encode(projectUrl),
    info: encoder.encode("AmuSlate console pairing storage v1"),
  }, seed, { name: "AES-GCM", length: 256 }, false, ["encrypt", "decrypt"]);
}

async function encrypt(token: string) {
  const nonce = crypto.getRandomValues(new Uint8Array(12));
  const bytes = new Uint8Array(await crypto.subtle.encrypt({ name: "AES-GCM", iv: nonce }, await storageKey(), encoder.encode(token)));
  return btoa(String.fromCharCode(...nonce, ...bytes));
}

async function decrypt(ciphertext: string) {
  const bytes = Uint8Array.from(atob(ciphertext), (character) => character.charCodeAt(0));
  return decoder.decode(await crypto.subtle.decrypt({ name: "AES-GCM", iv: bytes.slice(0, 12) }, await storageKey(), bytes.slice(12)));
}

Deno.serve(async (request) => {
  if (request.method === "OPTIONS") return new Response(null, { status: 204, headers });
  if (request.method !== "POST") return reply({ error: "method" }, 405);
  const apiKey = request.headers.get("apikey") ?? "";
  if (!apiKey || !publishableKeys.includes(apiKey)) return reply({ error: "unauthorized" }, 401);
  if (!serviceKey || !projectUrl) return reply({ error: "unavailable" }, 503);

  try {
    const reader = request.body?.getReader();
    if (!reader) return reply({ error: "request" }, 400);
    let size = 0;
    let body = "";
    for (;;) {
      const { done, value } = await reader.read();
      if (done) break;
      size += value.length;
      if (size > 256) {
        await reader.cancel();
        return reply({ error: "request" }, 400);
      }
      body += decoder.decode(value);
    }
    let data;
    try { data = JSON.parse(body); } catch { return reply({ error: "request" }, 400); }
    if (!data || typeof data !== "object") return reply({ error: "request" }, 400);

    if (data.action === "start" || data.action === "redeem") {
      if (typeof data.secret !== "string" || !/^[0-9a-f]{64}$/.test(data.secret))
        return reply({ error: "request" }, 400);
      const hash = await hashSecret(data.secret);
      if (data.action === "start") {
        const code = await rpc("start", { p_hash: hash });
        return code ? reply({ code }) : reply({ error: "busy" }, 429);
      }
      const ciphertext = await rpc("redeem", { p_hash: hash });
      return ciphertext ? reply({ access_token: await decrypt(ciphertext) }) : reply({ pending: true });
    }

    if (data.action === "approve") {
      if (typeof data.code !== "string" || !/^[0-9A-F]{10}$/.test(data.code))
        return reply({ error: "request" }, 400);
      const authorization = request.headers.get("Authorization") ?? "";
      const token = authorization.startsWith("Bearer ") ? authorization.slice(7) : "";
      if (!token || token.length > 1024) return reply({ error: "unauthorized" }, 401);
      const account = await fetch(`${projectUrl}/auth/v1/user`, { headers: { apikey: apiKey, Authorization: authorization } });
      if (!account.ok) return reply({ error: "unauthorized" }, 401);
      const identity = await account.json();
      if (!identity.id || identity.is_anonymous) return reply({ error: "unauthorized" }, 401);
      const approved = await rpc("approve", { p_code: data.code, p_ciphertext: await encrypt(token) });
      return approved ? reply({ approved: true }) : reply({ error: "expired_or_used" }, 409);
    }
    return reply({ error: "request" }, 400);
  } catch {
    return reply({ error: "unavailable" }, 503);
  }
});
