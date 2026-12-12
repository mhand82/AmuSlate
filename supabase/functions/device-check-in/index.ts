import { createClient } from "npm:@supabase/supabase-js@2.95.0";
import { corsHeaders, jsonResponse, requireEnv } from "../_shared/http.ts";

import { resolveAuthorizedScan } from './location_guard.ts';

type WifiAp = { bssid: string; rssi_dbm: number; channel?: number };
const UUID_RE = /^[0-9a-f]{8}-[0-9a-f]{4}-[1-8][0-9a-f]{3}-[89ab][0-9a-f]{3}-[0-9a-f]{12}$/i;
const BSSID_RE = /^(?:[0-9a-f]{2}:){5}[0-9a-f]{2}$/i;

function validateScan(value: unknown): WifiAp[] {
  if (!Array.isArray(value) || value.length > 16) throw new Error("wifi_aps must be an array of at most 16 access points");
  return value.map((entry) => {
    if (!entry || typeof entry !== "object") throw new Error("invalid Wi-Fi observation");
    const ap = entry as Record<string, unknown>;
    if ("ssid" in ap || "name" in ap) throw new Error("SSID/name fields are not accepted");
    const bssid = String(ap.bssid ?? "").toLowerCase();
    const rssi = Number(ap.rssi_dbm);
    const channel = ap.channel === undefined ? undefined : Number(ap.channel);
    if (!BSSID_RE.test(bssid) || !Number.isInteger(rssi) || rssi < -127 || rssi > 0) {
      throw new Error("invalid BSSID or RSSI");
    }
    if (channel !== undefined && (!Number.isInteger(channel) || channel < 1 || channel > 196)) {
      throw new Error("invalid Wi-Fi channel");
    }
    return { bssid, rssi_dbm: rssi, ...(channel === undefined ? {} : { channel }) };
  });
}

async function resolveWifiLocation(scan: WifiAp[]): Promise<Record<string, unknown> | null> {
  const endpoint = Deno.env.get("WIFI_GEOLOCATION_URL");
  const apiKey = Deno.env.get("WIFI_GEOLOCATION_API_KEY");
  if (!endpoint || !apiKey || scan.length === 0) return null;
  if (new URL(endpoint).protocol !== "https:") return null;

  // Provider adapter contract: accept { wifiAccessPoints: [{ macAddress, signalStrength }] }
  // and return { location: { lat, lng }, accuracy, confidence? }.
  const controller = new AbortController();
  const timeout = setTimeout(() => controller.abort(), 4500);
  try {
    const response = await fetch(endpoint, {
      method: "POST",
      redirect: "error",
      signal: controller.signal,
      headers: {
        "Content-Type": "application/json",
        "Authorization": `Bearer ${apiKey}`,
      },
      body: JSON.stringify({
        wifiAccessPoints: scan.map((ap) => ({
          macAddress: ap.bssid,
          signalStrength: ap.rssi_dbm,
          ...(ap.channel === undefined ? {} : { channel: ap.channel }),
        })),
      }),
    });
    if (!response.ok) return null;
    const data = await response.json();
    const lat = Number(data?.location?.lat);
    const lon = Number(data?.location?.lng);
    const accuracy = Number(data?.accuracy);
    const confidence = data?.confidence === undefined
      ? (Number.isFinite(accuracy) && accuracy <= 250 ? 0.9 : 0.75)
      : Number(data.confidence);
    if (!Number.isFinite(lat) || lat < -90 || lat > 90 ||
        !Number.isFinite(lon) || lon < -180 || lon > 180 ||
        !Number.isFinite(accuracy) || accuracy <= 0 || accuracy > 1000 ||
        !Number.isFinite(confidence) || confidence < 0 || confidence > 1) return null;
    return {
      lat,
      lon,
      accuracy_m: accuracy,
      confidence: Math.max(0, Math.min(1, confidence)),
      provider: Deno.env.get("WIFI_GEOLOCATION_PROVIDER") ?? "configured-provider",
    };
  } catch {
    return null;
  } finally {
    clearTimeout(timeout);
  }
}

Deno.serve(async (req: Request) => {
  if (req.method === "OPTIONS") return new Response("ok", { headers: corsHeaders });
  if (req.method !== "POST") return jsonResponse({ error: "method_not_allowed" }, 405);

  try {
    const token = req.headers.get("x-device-token") ?? "";
    if (token.length < 32 || token.length > 256) return jsonResponse({ error: "device_auth_failed" }, 401);

    const body = await req.json();
    if (!body || typeof body !== "object" || !UUID_RE.test(String(body.device_id ?? ""))) {
      return jsonResponse({ error: "invalid_device_id" }, 400);
    }
    const observedAt = new Date(body.observed_at);
    if (!Number.isFinite(observedAt.getTime())) return jsonResponse({ error: "invalid_observed_at" }, 400);
    const battery = body.battery_pct === null || body.battery_pct === undefined ? null : Number(body.battery_pct);
    if (battery !== null && (!Number.isInteger(battery) || battery < 0 || battery > 100)) {
      return jsonResponse({ error: "invalid_battery_pct" }, 400);
    }

    const wifiAps = validateScan(body.wifi_aps ?? []);
    if (!UUID_RE.test(String(body.submission_id ?? ""))) {
      return jsonResponse({ error: "invalid_submission_id" }, 400);
    }
    if (body.nearby_units != null || (body.scan_completed !== undefined &&
        typeof body.scan_completed !== "boolean")) {
      return jsonResponse({ error: "invalid_scan_metadata" }, 400);
    }
    const scanCompleted = body.scan_completed === true;
    const directiveId = body.location_directive_id ?? null;
    if (directiveId !== null && (typeof directiveId !== "string" || !UUID_RE.test(directiveId))) {
      return jsonResponse({ error: "invalid_location_directive_id" }, 400);
    }

    const supabase = createClient(requireEnv("SUPABASE_URL"), (Deno.env.get("SUPABASE_SECRET_KEY") ?? requireEnv("SUPABASE_SERVICE_ROLE_KEY")), {
      auth: { persistSession: false, autoRefreshToken: false },
    });

    const { data: authorization, error: authError } = await supabase.rpc("device_checkin_authorize_v2", {
      p_device_id: body.device_id,
      p_device_token: token,
    });
    if (authError || !authorization) return jsonResponse({ error: "device_auth_failed" }, 401);

    const resolvedLocation = await resolveAuthorizedScan(wifiAps, scanCompleted, directiveId, async () => {
      const { data, error } = await supabase.rpc("device_checkin_authorize_v2", {
        p_device_id: body.device_id,
        p_device_token: token,
      });
      return error ? null : data;
    }, resolveWifiLocation);
    const { data, error } = await supabase.rpc("record_device_checkin_v2", {
      p_device_id: body.device_id,
      p_device_token: token,
      p_submission_id: body.submission_id,
      p_observed_at: observedAt.toISOString(),
      p_battery_pct: battery,
      p_wifi_aps: wifiAps,
      p_resolved_location: resolvedLocation,
      p_scan_completed: scanCompleted,
      p_location_directive_id: directiveId,
    });
    if (error) {
      // Avoid returning SQL details or secrets to the device.
      return jsonResponse({ error: "checkin_rejected" }, error.code === "28000" ? 401 : 400);
    }

    return jsonResponse({ accepted: true, ...data });
  } catch (error) {
    const message = error instanceof Error ? error.message : "internal_error";
    if (message.startsWith("Missing required environment variable")) return jsonResponse({ error: "server_not_configured" }, 503);
    return jsonResponse({ error: "invalid_request" }, 400);
  }
});
