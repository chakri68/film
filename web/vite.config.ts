import react from "@vitejs/plugin-react";
import { defineConfig } from "vite";

// Built pages may only talk to themselves, so no photo data can leave the computer.
const policy = "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; img-src 'self' data: blob:; connect-src 'self'";
export default defineConfig({
  plugins: [
    react(),
    {
      name: "content-policy",
      apply: "build",
      transformIndexHtml: () => [{ tag: "meta", attrs: { "http-equiv": "Content-Security-Policy", content: policy }, injectTo: "head-prepend" }],
    },
  ],
});
