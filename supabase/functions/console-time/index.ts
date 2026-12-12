const keyName = "AMUSLATE_CLOCK_PKCS8";
let signingKey: Promise<CryptoKey> | undefined;

Deno.serve(async (request) => {
  if (request.method !== "GET") {
    return new Response(null, { status: 405, headers: { Allow: "GET" } });
  }
  const suppliedKey = request.headers.get("apikey") ?? "";
  const publishableKeys = Object.values(
    JSON.parse(Deno.env.get("SUPABASE_PUBLISHABLE_KEYS") ?? "{}"),
  );
  if (!suppliedKey || !publishableKeys.includes(suppliedKey)) {
    return new Response(null, { status: 401 });
  }
  const nonce = new URL(request.url).searchParams.get("nonce");
  if (nonce?.length !== 32 || /[^0-9a-f]/.test(nonce)) {
    return new Response(null, { status: 400 });
  }
  const encodedKey = Deno.env.get(keyName);
  if (!encodedKey) return new Response(null, { status: 503 });

  try {
    signingKey ??= crypto.subtle.importKey(
      "pkcs8",
      Uint8Array.from(atob(encodedKey), (character) => character.charCodeAt(0)),
      { name: "RSASSA-PKCS1-v1_5", hash: "SHA-256" },
      false,
      ["sign"],
    );
    const now = Math.floor(Date.now() / 1000);
    const message = `AMUSLATE-TIME-V1\n${nonce}\n${now}`;
    const signature = await crypto.subtle.sign(
      "RSASSA-PKCS1-v1_5",
      await signingKey,
      new TextEncoder().encode(message),
    );
    const hex = Array.from(new Uint8Array(signature), (byte) =>
      byte.toString(16).padStart(2, "0")
    ).join("");
    return new Response(`${message}\n${hex}`, {
      headers: { "Cache-Control": "no-store", "Content-Type": "text/plain" },
    });
  } catch {
    return new Response(null, { status: 503 });
  }
});
