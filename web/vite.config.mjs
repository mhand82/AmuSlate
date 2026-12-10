import { fileURLToPath } from "node:url";
import { defineConfig } from "vite";

export default defineConfig({
  build: {
    rollupOptions: {
      input: {
        owner: fileURLToPath(new URL("./index.html", import.meta.url)),
        provision: fileURLToPath(new URL("./provision/index.html", import.meta.url)),
      },
    },
  },
});
