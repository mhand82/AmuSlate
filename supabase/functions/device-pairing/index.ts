import { createClient } from "npm:@supabase/supabase-js@2.95.0";
import { corsHeaders, jsonResponse, requireEnv } from "../_shared/http.ts";

const MAX_BODY_BYTES = 2048;
const UUID = /^[0-9a-f]{8}-[0-9a-f]{4}-4[0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/;
const HARDWARE_UID = /^[A-Za-z0-9][A-Za-z0-9_.:-]{3,127}$/;
const HEX_SECRET = /^[0-9a-f]{64}$/;

async function readRequest(request: Request): Promise<Record<string, unknown> | null> {
  if (!request.body) return null;
  const bytes = new Uint8Array(MAX_BODY_BYTES);
  const reader = request.body.getReader();
  let used = 0;
  try {
    while (true) {
      const chunk = await reader.read();
      if (chunk.done) break;
      if (chunk.value.length > bytes.length - used) {
        await reader.cancel();
        return null;
      }
      bytes.set(chunk.value, used);
      used += chunk.value.length;
    }
  } finally {
    reader.releaseLock();
  }
  const parsed: unknown = JSON.parse(new TextDecoder("utf-8", { fatal: true }).decode(bytes.subarray(0, used)));
  return typeof parsed === "object" && parsed !== null && !Array.isArray(parsed)
    ? parsed as Record<string, unknown>
    : null;
}

function matches(value: unknown, pattern: RegExp): value is string {
  return typeof value === "string" && pattern.test(value);
}

Deno.serve(async (request: Request) => {
  if (request.method === "OPTIONS") return new Response("ok", { headers: corsHeaders });
  if (request.method !== "POST") return jsonResponse({ error: "method_not_allowed" }, 405);

  let body: Record<string, unknown> | null;
  try {
    body = await readRequest(request);
  } catch {
    return jsonResponse({ error: "invalid_pairing_request" }, 400);
  }
  if (!body || !matches(body.attempt_id, UUID)) return jsonResponse({ error: "invalid_pairing_request" }, 400);

  let functionName: string;
  let arguments_: Record<string, string>;
  if (body.action === "begin" && matches(body.hardware_uid, HARDWARE_UID) &&
      matches(body.setup_key, HEX_SECRET) && matches(body.display_code_hash, HEX_SECRET) &&
      matches(body.poll_secret_hash, HEX_SECRET) && matches(body.checkin_token_hash, HEX_SECRET)) {
    functionName = "begin_device_pairing";
    arguments_ = {
      p_hardware_uid: body.hardware_uid,
      p_setup_key: body.setup_key,
      p_attempt_id: body.attempt_id,
      p_display_code_hash: body.display_code_hash,
      p_poll_secret_hash: body.poll_secret_hash,
      p_checkin_token_hash: body.checkin_token_hash,
    };
  } else if (body.action === "poll" && matches(body.poll_secret, HEX_SECRET)) {
    functionName = "poll_device_pairing";
    arguments_ = { p_attempt_id: body.attempt_id, p_poll_secret: body.poll_secret };
  } else {
    return jsonResponse({ error: "invalid_pairing_request" }, 400);
  }

  try {
    const client = createClient(
      requireEnv("SUPABASE_URL"),
      Deno.env.get("SUPABASE_SECRET_KEY") ?? requireEnv("SUPABASE_SERVICE_ROLE_KEY"),
      { auth: { persistSession: false, autoRefreshToken: false } },
    );
    const { data, error } = await client.rpc(functionName, arguments_);
    if (error) {
      if (error.code === "42501") return jsonResponse({ error: "device_pairing_denied" }, 403);
      if (error.code === "22023") return jsonResponse({ error: "invalid_pairing_request" }, 400);
      if (error.code === "23505" || error.code === "55000") {
        return jsonResponse({ error: "device_pairing_conflict" }, 409);
      }
      return jsonResponse({ error: "pairing_unavailable" }, 503);
    }
    if (!data || data.attempt_id !== body.attempt_id || typeof data.device_id !== "string" ||
        !["pending", "paired", "expired"].includes(data.state)) {
      return jsonResponse({ error: "pairing_unavailable" }, 503);
    }
    const response = jsonResponse({
      device_id: data.device_id,
      attempt_id: data.attempt_id,
      state: data.state,
      expires_at: data.expires_at,
      paired_at: data.paired_at,
    });
    response.headers.set("Cache-Control", "no-store");
    return response;
  } catch {
    return jsonResponse({ error: "pairing_unavailable" }, 503);
  }
});
