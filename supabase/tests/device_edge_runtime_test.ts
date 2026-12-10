// Isolated Edge handler checks. All HTTP calls are intercepted in process.
type Handler = (request: Request) => Response | Promise<Response>;
type MockFetch = (url: URL, request: RequestInit) => Response;

function check(condition: unknown, message: string): asserts condition {
  if (!condition) throw new Error(message);
}

async function captureHandler(path: string): Promise<Handler> {
  const serve = Deno.serve;
  let handler: Handler | undefined;
  Deno.serve = ((callback: Handler) => {
    handler = callback;
  }) as unknown as typeof Deno.serve;
  try {
    await import(path);
  } finally {
    Deno.serve = serve;
  }
  check(handler, "Edge module did not register a handler");
  return handler;
}

async function withMockFetch(mock: MockFetch, run: () => Promise<void>) {
  const fetch = globalThis.fetch;
  const environment: Record<string, string> = {
    SUPABASE_URL: "https://database.invalid",
    SUPABASE_SECRET_KEY: "isolated-test-key",
    WIFI_GEOLOCATION_URL: "https://location.invalid",
    WIFI_GEOLOCATION_API_KEY: "isolated-test-provider-key",
    ALERT_DISPATCH_SECRET: "isolated-test-dispatch-secret",
    LOCATION_ALERT_WEBHOOK_URL: "https://webhook.invalid",
    LOCATION_ALERT_WEBHOOK_SECRET: "isolated-webhook-secret",
  };
  const previous = new Map<string, string | undefined>();
  for (const [key, value] of Object.entries(environment)) {
    previous.set(key, Deno.env.get(key));
    Deno.env.set(key, value);
  }
  globalThis.fetch = async (input, init) => mock(new URL(String(input)), init ?? {});
  try {
    await run();
  } finally {
    globalThis.fetch = fetch;
    for (const [key, value] of previous) {
      if (value === undefined) Deno.env.delete(key);
      else Deno.env.set(key, value);
    }
  }
}

Deno.test("check-in forwards location only for a completed scan of the active directive", async () => {
  const handle = await captureHandler("../functions/device-check-in/index.ts");
  const reports: Record<string, unknown>[] = [];
  let providerCalls = 0;
  await withMockFetch((url, request) => {
    if (url.hostname === "location.invalid") {
      check(request.redirect === "error", "provider redirect could forward observations");
      providerCalls++;
      return Response.json({
        location: { lat: providerCalls === 1 ? 12 : null, lng: providerCalls === 1 ? 13 : null },
        accuracy: 90, confidence: 0.9,
      });
    }
    if (url.pathname.endsWith("/device_checkin_authorize")) {
      return Response.json({
        owner_id: "owner-fixture", location_tracking_enabled: true,
        request_location_next_wake: true, is_lost: false, location_request_version: 7,
      });
    }
    if (url.pathname.endsWith("/record_device_checkin")) {
      reports.push(JSON.parse(String(request.body)));
      return Response.json({ directives: { location_request_version: 7 } });
    }
    throw new Error(`Unexpected request: ${url.hostname}${url.pathname}`);
  }, async () => {
    const base = { device_id: "00000000-0000-4000-8000-000000000001", observed_at: "2026-12-10T17:00:00Z" };
    const scan = { wifi_aps: [{ bssid: "02:11:22:33:44:55", rssi_dbm: -60 }], nearby_units: ["fixture"] };
    for (const body of [base, { ...base, ...scan, location_request_version: 6 },
      { ...base, ...scan, location_request_version: 7 }, { ...base, ...scan, location_request_version: 7 }]) {
      const response = await handle(new Request("https://checkin.invalid", {
        method: "POST",
        headers: { "x-device-token": "isolated-device-token-0123456789abcdef" },
        body: JSON.stringify(body),
      }));
      check(response.ok, "valid isolated check-in request was rejected");
    }
    check(providerCalls === 2 && reports.length === 4, "stale or empty poll reached provider");
    for (const report of reports.slice(0, 2)) {
      check(report.p_scan_completed === false && report.p_nearby_units === null &&
        report.p_resolved_location === null && report.p_location_request_version === null,
        "unapproved location reached database");
    }
    check(reports[2].p_scan_completed === true && reports[2].p_location_request_version === 7 &&
      reports[2].p_resolved_location, "eligible scan did not reach database");
    check(reports[3].p_scan_completed === true && reports[3].p_resolved_location === null,
      "null provider coordinates produced a location");
  });
});

Deno.test("dispatcher skips a claim cancelled before external delivery", async () => {
  const handle = await captureHandler("../functions/dispatch-location-alerts/index.ts");
  const delivered: string[] = [];
  const marked: string[] = [];
  await withMockFetch((url, request) => {
    const body = JSON.parse(String(request.body));
    if (url.pathname.endsWith("/claim_pending_location_alerts")) {
      return Response.json([
        { outbox_id: "cancelled", event_id: "cancelled", latitude: 12, longitude: 13 },
        { outbox_id: "allowed", event_id: "allowed", latitude: 12, longitude: 13 },
      ]);
    }
    if (url.pathname.endsWith("/location_alert_still_authorized")) {
      return Response.json(body.p_outbox_id === "allowed");
    }
    if (url.hostname === "webhook.invalid") {
      check(request.redirect === "error", "alert redirect could forward location");
      delivered.push(body.event_id);
      return new Response(null, { status: 204 });
    }
    if (url.pathname.endsWith("/mark_location_alert_delivered")) {
      marked.push(body.p_outbox_id);
      return new Response(null, { status: 204 });
    }
    throw new Error(`Unexpected request: ${url.hostname}${url.pathname}`);
  }, async () => {
    const response = await handle(new Request("https://dispatch.invalid", {
      method: "POST",
      headers: { "x-dispatch-secret": "isolated-test-dispatch-secret" },
    }));
    const summary = await response.json();
    check(response.ok && summary.claimed === 2 && summary.delivered === 1 && summary.failed === 0,
      "unexpected dispatch summary");
    check(delivered.join() === "allowed" && marked.join() === "allowed", "cancelled location reached delivery");
  });
});

Deno.test("pairing Edge accepts only bounded device proofs and returns safe status", async () => {
  const handle = await captureHandler("../functions/device-pairing/index.ts");
  const attemptId = "00000000-0000-4000-8000-000000000123";
  const deviceId = "00000000-0000-4000-8000-000000000456";
  const setupKey = "a1".repeat(32);
  const pollSecret = "b2".repeat(32);
  const calls: Record<string, unknown>[] = [];
  let denyPoll = false;

  await withMockFetch((url, request) => {
    const arguments_ = JSON.parse(String(request.body));
    calls.push(arguments_);
    if (url.pathname.endsWith("/begin_device_pairing")) {
      check(arguments_.p_setup_key === setupKey && arguments_.p_attempt_id === attemptId, "begin proof changed");
      check(!("p_checkin_token" in arguments_) && !("p_display_code" in arguments_), "raw secret reached database");
    } else {
      check(url.pathname.endsWith("/poll_device_pairing") && arguments_.p_poll_secret === pollSecret,
        "incorrect poll contract");
      if (denyPoll) {
        return Response.json({ code: "42501", message: "private diagnostic" }, { status: 403 });
      }
    }
    return Response.json({ device_id: deviceId, attempt_id: attemptId, state: "pending", setup_key: setupKey });
  }, async () => {
    const send = (body: unknown) => handle(new Request("https://pairing.invalid", {
      method: "POST", body: JSON.stringify(body), headers: { "Content-Type": "application/json" },
    }));
    let response = await send({ action: "poll", attempt_id: attemptId, poll_secret: "too short" });
    check(response.status === 400, "malformed poll proof accepted");
    response = await send({ action: "poll", attempt_id: attemptId, poll_secret: pollSecret, extra: "x".repeat(3000) });
    check(response.status === 400 && calls.length === 0, "oversized request reached upstream");

    response = await send({
      action: "begin", attempt_id: attemptId, hardware_uid: "ESP32-fixture", setup_key: setupKey,
      display_code_hash: "c3".repeat(32), poll_secret_hash: "d4".repeat(32), checkin_token_hash: "e5".repeat(32),
      checkin_token: "unrelated extra field",
    });
    let report = await response.json();
    check(response.ok && response.headers.get("Cache-Control") === "no-store" &&
      report.device_id === deviceId && !("setup_key" in report), "unsafe pairing response");
    response = await send({ action: "poll", attempt_id: attemptId, poll_secret: pollSecret });
    check(response.ok, "valid poll failed");
    denyPoll = true;
    response = await send({ action: "poll", attempt_id: attemptId, poll_secret: pollSecret });
    report = await response.json();
    check(response.status === 403 && report.error === "device_pairing_denied" && !("message" in report),
      "pairing error exposed internal details");
  });
});
