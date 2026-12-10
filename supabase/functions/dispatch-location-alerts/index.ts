import { createClient } from "npm:@supabase/supabase-js@2.95.0";
import { corsHeaders, jsonResponse, requireEnv } from "../_shared/http.ts";

Deno.serve(async (req: Request) => {
  if (req.method === "OPTIONS") return new Response("ok", { headers: corsHeaders });
  if (req.method !== "POST") return jsonResponse({ error: "method_not_allowed" }, 405);

  try {
    const expected = requireEnv("ALERT_DISPATCH_SECRET");
    if (req.headers.get("x-dispatch-secret") !== expected) {
      return jsonResponse({ error: "unauthorized" }, 401);
    }

    const supabase = createClient(requireEnv("SUPABASE_URL"), (Deno.env.get("SUPABASE_SECRET_KEY") ?? requireEnv("SUPABASE_SERVICE_ROLE_KEY")), {
      auth: { persistSession: false, autoRefreshToken: false },
    });
    const webhookUrl = Deno.env.get("LOCATION_ALERT_WEBHOOK_URL");
    const webhookSecret = Deno.env.get("LOCATION_ALERT_WEBHOOK_SECRET");
    if (!webhookUrl || !webhookSecret) return jsonResponse({ error: "alert_delivery_not_configured" }, 503);
    if (new URL(webhookUrl).protocol !== "https:") return jsonResponse({ error: "https_webhook_required" }, 500);

    const { data: events, error } = await supabase.rpc("claim_pending_location_alerts", { p_limit: 20 });
    if (error) throw new Error("Unable to claim alert events");

    let delivered = 0;
    let failed = 0;
    for (const event of events ?? []) {
      const { data: authorized, error: authorizationError } = await supabase.rpc("location_alert_still_authorized", {
        p_outbox_id: event.outbox_id,
      });
      if (authorizationError) {
        failed++;
        continue;
      }
      if (authorized !== true) continue;

      const payload = {
        event_id: event.event_id,
        device_id: event.device_id,
        owner_id: event.owner_id,
        event_type: event.event_type,
        location: {
          latitude: event.latitude,
          longitude: event.longitude,
          accuracy_m: event.accuracy_m,
          confidence: event.confidence,
          provider: event.provider,
          observed_at: event.observed_at,
        },
      };
      let success = false;
      let errorText = "delivery_failed";
      try {
        const response = await fetch(webhookUrl, {
          method: "POST",
          redirect: "error",
          headers: {
            "Content-Type": "application/json",
            "Authorization": `Bearer ${webhookSecret}`,
            "Idempotency-Key": event.outbox_id,
          },
          body: JSON.stringify(payload),
          signal: AbortSignal.timeout(5000),
        });
        success = response.ok;
        if (!success) errorText = `webhook_http_${response.status}`;
      } catch {
        errorText = "webhook_network_error";
      }

      const { error: markError } = await supabase.rpc("mark_location_alert_delivered", {
        p_outbox_id: event.outbox_id,
        p_success: success,
        p_error: success ? null : errorText,
      });
      if (markError) failed++;
      else if (success) delivered++;
      else failed++;
    }

    return jsonResponse({ claimed: events?.length ?? 0, delivered, failed });
  } catch {
    return jsonResponse({ error: "dispatch_failed" }, 500);
  }
});
