import { defineConfig } from "@playwright/test";

export default defineConfig({
  testDir: "./tests",
  testMatch: "**/*.browser.mjs",
  fullyParallel: true,
  workers: 2,
  use: {
    baseURL: "http://127.0.0.1:3110",
    launchOptions: process.env.PLAYWRIGHT_CHROMIUM_PATH
      ? { executablePath: process.env.PLAYWRIGHT_CHROMIUM_PATH }
      : {},
  },
  webServer: {
    command: "npm run dev -- --port 3110 --strictPort",
    url: "http://127.0.0.1:3110",
    env: {
      VITE_SUPABASE_URL: "https://amuslate-pairing-test.invalid",
      VITE_SUPABASE_PUBLISHABLE_KEY: "sb_publishable_isolated_test",
    },
  },
});
