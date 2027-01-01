import react from "@vitejs/plugin-react";
import { createHash } from "node:crypto";
import { readdirSync, readFileSync, writeFileSync } from "node:fs";
import { join, resolve } from "node:path";
import { defineConfig } from "vite";

const sha256 = (...data: (Buffer | string)[]) => data.reduce((h, d) => h.update(d), createHash("sha256")).digest("hex");
const wasm = join(import.meta.dirname, "public/wasm");
// Names the engine's files by what is in them, so a page never gets those of another version.
const engine = sha256(...readdirSync(wasm).sort().map((f) => readFileSync(join(wasm, f)))).slice(0, 12);

// Built pages may only talk to themselves, so no photo data can leave the computer.
const policy = "default-src 'self'; script-src 'self' 'wasm-unsafe-eval'; img-src 'self' data: blob:; connect-src 'self'";
let out = "dist";
export default defineConfig({
  define: { __ENGINE_FILES__: JSON.stringify(engine) },
  plugins: [
    react(),
    {
      name: "content-policy",
      apply: "build",
      transformIndexHtml: () => [{ tag: "meta", attrs: { "http-equiv": "Content-Security-Policy", content: policy }, injectTo: "head-prepend" }],
    },
    {
      name: "offline",
      apply: "build",
      configResolved: (config) => void (out = resolve(config.root, config.build.outDir)),
      closeBundle() {
        const files = readdirSync(out, { recursive: true, withFileTypes: true })
          .filter((f) => f.isFile() && f.name !== "sw.js")
          .map((f) => join(f.parentPath, f.name).slice(out.length))
          .sort()
          .map((path) => [path === "/index.html" ? "/" : /^\/wasm\/.*(mjs|wasm|json)$/.test(path) ? `${path}?v=${engine}` : path, sha256(readFileSync(join(out, path)))]);
        const worker = readFileSync(join(import.meta.dirname, "offline/sw.js"), "utf8");
        const filled = worker.replace("FILES = []", `FILES = ${JSON.stringify(files)}`).replace('VERSION = ""', `VERSION = "${sha256(worker, JSON.stringify(files)).slice(0, 12)}"`);
        if (!filled.includes("index") || filled.includes('VERSION = ""')) throw new Error("The offline worker could not be filled in.");
        writeFileSync(join(out, "sw.js"), filled);
      },
    },
  ],
});
