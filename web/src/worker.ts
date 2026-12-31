import type { Reply, Request } from "./protocol";

interface Engine {
  HEAPU8: Uint8Array;
  UTF8ToString(p: number): string;
  stringToNewUTF8(s: string): number;
  _malloc(n: number): number;
  _free(p: number): void;
  _dk_load_profiles(p: number): number;
  _dk_wedge(p: number): number;
  _dk_decode(p: number, n: number): number;
  _dk_preview(): number;
  _dk_preview_width(): number;
  _dk_preview_height(): number;
  _dk_frame(w: number, h: number): number;
  _dk_heap(): number;
}
const base = new URL("/wasm/", self.location.origin);
const ready = start();

async function start(): Promise<Engine> {
  const { default: create } = await import(/* @vite-ignore */ new URL("darkroom.mjs", base).href);
  const engine: Engine = await create({ locateFile: (f: string) => new URL(f, base).href });
  const profiles = await (await fetch(new URL("profiles.json", base))).text();
  const loaded = withString(engine, profiles, (p) => engine._dk_load_profiles(p));
  if (!loaded.ok) throw new Error(loaded.error);
  return engine;
}
function withString(e: Engine, s: string, f: (p: number) => number) {
  const p = e.stringToNewUTF8(s);
  try {
    return JSON.parse(e.UTF8ToString(f(p)));
  } finally {
    e._free(p);
  }
}
function run(e: Engine, m: Request): Omit<Reply, "heapBytes" | "milliseconds"> {
  if (m.type === "wedge") return withString(e, m.process, (p) => e._dk_wedge(p));
  if (m.type === "frame") {
    const { ok, error, ...frame } = JSON.parse(e.UTF8ToString(e._dk_frame(m.width, m.height)));
    return ok ? { ok, frame } : { ok, error };
  }
  const n = m.bytes.byteLength;
  const p = e._malloc(n || 1);
  if (!p) return { ok: false, error: "Not enough memory to open this file." };
  try {
    e.HEAPU8.set(new Uint8Array(m.bytes), p);
    const manifest = JSON.parse(e.UTF8ToString(e._dk_decode(p, n)));
    if (!manifest.ok) return { ok: false, error: manifest.error };
    const width = e._dk_preview_width(), height = e._dk_preview_height(), at = e._dk_preview();
    const pixels = new Uint8ClampedArray(e.HEAPU8.slice(at, at + width * height * 4).buffer);
    return { ok: true, manifest, preview: width ? { width, height, pixels } : undefined };
  } finally {
    e._free(p);
  }
}
self.onmessage = async (event: MessageEvent<{ id: number; request: Request }>) => {
  const { id, request } = event.data;
  let reply: Reply;
  const began = performance.now();
  try {
    const engine = await ready;
    const start = performance.now();
    const result = run(engine, request);
    reply = { ...result, heapBytes: engine._dk_heap(), milliseconds: performance.now() - start };
  } catch (error) {
    reply = { ok: false, error: String(error), heapBytes: 0, milliseconds: performance.now() - began };
  }
  self.postMessage({ id, reply }, { transfer: reply.preview ? [reply.preview.pixels.buffer] : [] });
};
