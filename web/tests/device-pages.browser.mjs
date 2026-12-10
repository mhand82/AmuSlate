import { test, expect } from "@playwright/test";

const BASE = "https://amuslate-pairing-test.invalid";
const OWNER = "00000000-0000-4000-8000-000000000011";
const OTHER = "00000000-0000-4000-8000-000000000012";
const DEVICE = "00000000-0000-4000-8000-000000000013";
const HARDWARE = "ESP32-AABBCC001122";
const CODE = "1234567890abcdef";
const KEY = "f".repeat(64);
const FUTURE = "2037-04-03T12:34:56.123456Z";

function authReceipt(id, email) {
  const expires = Math.floor(Date.now() / 1000) + 3600;
  const body = Buffer.from(JSON.stringify({ sub: id, exp: expires, role: "authenticated" })).toString("base64url");
  return {
    access_token: `test.${body}.signature`, refresh_token: "isolated-refresh-token", token_type: "bearer",
    expires_in: 3600, expires_at: expires, user: { id, email, aud: "authenticated", role: "authenticated" },
  };
}

function bearerSubject(request) {
  const token = request.headers().authorization.split(" ")[1];
  return JSON.parse(Buffer.from(token.split(".")[1], "base64url")).sub;
}

async function authApi(page) {
  await page.route(`${BASE}/auth/v1/**`, async (route) => {
    const url = new URL(route.request().url());
    if (url.pathname.endsWith("/logout")) return route.fulfill({ status: 204 });
    expect(url.searchParams.get("grant_type")).toBe("password");
    const { email, password } = route.request().postDataJSON();
    expect(password).toBe("isolated-password");
    await route.fulfill({ json: authReceipt(email.startsWith("second") ? OTHER : OWNER, email) });
  });
}

async function signIn(page, email = "owner@example.test") {
  await page.getByLabel("Email address").fill(email);
  await page.getByLabel("Password").fill("isolated-password");
  await page.getByRole("button", { name: "Sign in", exact: true }).click();
  await expect(page.getByRole("button", { name: "Sign out" })).toBeVisible();
}

async function enterCode(page, code = "1234-5678-90AB-CDEF") {
  await page.getByLabel("Device ID").fill(HARDWARE);
  await page.getByLabel("Pairing code").fill(code);
  await page.getByRole("button", { name: "Pair console" }).click();
}

test("owner retries a code, views a console and explicitly revokes it", async ({ page }) => {
  await page.setViewportSize({ width: 360, height: 800 });
  await authApi(page);
  let paired = false;
  let removals = 0;
  await page.route(`${BASE}/rest/v1/rpc/**`, async (route) => {
    expect(bearerSubject(route.request())).toBe(OWNER);
    const method = new URL(route.request().url()).pathname.split("/").at(-1);
    const args = route.request().postDataJSON();
    if (method === "list_my_paired_devices") {
      return route.fulfill({ json: paired ? [{
        device_id: DEVICE, hardware_uid: HARDWARE, friendly_name: "<Kitchen console>",
      }] : [] });
    }
    if (method === "confirm_device_pairing") {
      expect(args.p_hardware_uid).toBe(HARDWARE);
      if (args.p_display_code !== CODE) return route.fulfill({ status: 403, json: { code: "42501" } });
      paired = true;
      return route.fulfill({ json: { device_id: DEVICE, state: "paired" } });
    }
    expect(method).toBe("revoke_device_pairing");
    expect(args.p_device_id).toBe(DEVICE);
    removals++;
    paired = false;
    return route.fulfill({ json: true });
  });

  await page.goto("/");
  await signIn(page);
  await expect(page.getByText("No paired consoles yet.")).toBeVisible();
  await enterCode(page, "0000-0000-0000-0000");
  await expect(page.getByRole("status")).toContainText("Pairing was declined");
  await enterCode(page);
  await expect(page.getByRole("status")).toContainText("Console paired");
  await expect(page.getByRole("heading", { name: "<Kitchen console>" })).toBeVisible();
  await expect(page.getByLabel("Pairing code")).toHaveValue("");
  expect(await page.evaluate(() => document.documentElement.scrollWidth)).toBe(360);

  await page.getByRole("button", { name: "Remove <Kitchen console>" }).click();
  await page.getByRole("button", { name: "Keep console" }).click();
  expect(removals).toBe(0);
  await page.getByRole("button", { name: "Remove <Kitchen console>" }).click();
  await page.getByRole("button", { name: "Remove console", exact: true }).click();
  await expect(page.getByRole("status")).toHaveText("Console removed.");
  expect(removals).toBe(1);
  await expect(page.getByRole("heading", { name: "<Kitchen console>" })).toHaveCount(0);
});

test("sign-out and a new account discard pairing details and old responses", async ({ page }) => {
  await authApi(page);
  let release;
  const gate = new Promise((resolve) => { release = resolve; });
  let started;
  const firstRequest = new Promise((resolve) => { started = resolve; });
  await page.route(`${BASE}/rest/v1/rpc/**`, async (route) => {
    const method = new URL(route.request().url()).pathname.split("/").at(-1);
    if (method === "confirm_device_pairing") {
      expect(bearerSubject(route.request())).toBe(OWNER);
      started();
      await gate;
      return route.fulfill({ json: { state: "paired", device_id: DEVICE } });
    }
    return route.fulfill({ json: bearerSubject(route.request()) === OWNER
      ? [{ device_id: DEVICE, hardware_uid: HARDWARE, friendly_name: "First account's console" }]
      : [] });
  });
  try {
    await page.goto("/");
    await signIn(page);
    await expect(page.getByRole("heading", { name: "First account's console" })).toBeVisible();
    await enterCode(page);
    await firstRequest;
    await page.getByRole("button", { name: "Sign out" }).click();
    await expect(page.getByLabel("Email address")).toBeVisible();
    await signIn(page, "second@example.test");
    release();
    await expect(page.getByText("No paired consoles yet.")).toBeVisible();
    await expect(page.getByRole("heading", { name: "First account's console" })).toHaveCount(0);
    await expect(page.getByLabel("Pairing code")).toHaveValue("");
    await expect(page.getByRole("status")).not.toContainText("Console paired");
  } finally {
    release();
  }
});

test("operator sees a transient setup key and scope failures", async ({ page }) => {
  await authApi(page);
  let canProvision = false;
  await page.route(`${BASE}/rest/v1/rpc/admin_provision_device`, async (route) => {
    expect(bearerSubject(route.request())).toBe(OWNER);
    expect(route.request().postDataJSON()).toEqual({ p_hardware_uid: HARDWARE, p_friendly_name: "Lab unit" });
    return route.fulfill(canProvision
      ? { json: { device_id: DEVICE, setup_key: KEY, expires_at: FUTURE } }
      : { status: 403, json: { code: "42501" } });
  });
  await page.goto("/provision/");
  await signIn(page);
  await page.getByLabel("Device ID").fill(HARDWARE);
  await page.getByLabel("Inventory name").fill("Lab unit");
  await page.getByRole("button", { name: "Issue key" }).click();
  await expect(page.getByRole("status")).toContainText("does not have the device provisioning permission");
  await expect(page.getByLabel("One-time setup key")).toBeHidden();

  canProvision = true;
  await page.getByRole("button", { name: "Issue key" }).click();
  await expect(page.getByLabel("One-time setup key")).toHaveAttribute("type", "password");
  await page.getByRole("button", { name: "Show key" }).click();
  await expect(page.getByLabel("One-time setup key")).toHaveValue(KEY);
  expect(await page.evaluate((key) => JSON.stringify(sessionStorage).includes(key), KEY)).toBe(false);
  await page.getByRole("button", { name: "Dismiss" }).click();
  await expect(page.getByLabel("One-time setup key")).toHaveValue("");
  await expect(page.getByLabel("One-time setup key")).toBeHidden();
});
