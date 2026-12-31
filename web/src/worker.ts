import type { Reply, Request } from "./protocol";

interface Engine {
  HEAPU8: Uint8Array;
  UTF8ToString(p: number): string;
  stringToNewUTF8(s: string): number;
  _malloc(n: number): number;
  _free(p: number): void;
  _dk_load_profiles(p: number): number;
  _dk_wedge(p: number): number;
  _dk_open(p: number, n: number): number;
  _dk_open_picture(p: number, w: number, h: number): number;
  _dk_render(recipe: number, longEdge: number, draft: number): number;
  _dk_pixels(): number;
  _dk_frame(w: number, h: number): number;
  _dk_heap(): number;
}
type Result = Omit<Reply, "heapBytes" | "milliseconds">;

const base = new URL("/wasm/", self.location.origin);
let profileHashes: Record<string, string> = {};
const ready = start();

async function sha256(data: BufferSource): Promise<string> {
  const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", data));
  return Array.from(digest, (b) => b.toString(16).padStart(2, "0")).join("");
}
async function start(): Promise<Engine> {
  const { default: create } = await import(/* @vite-ignore */ new URL("darkroom.mjs", base).href);
  const engine: Engine = await create({ locateFile: (f: string) => new URL(f, base).href });
  const text = await (await fetch(new URL("profiles.json", base))).text();
  const loaded = withString(engine, text, (p) => engine._dk_load_profiles(p));
  if (!loaded.ok) throw new Error(loaded.error);
  for (const [name, value] of Object.entries(JSON.parse(text)))
    profileHashes[name] = await sha256(new TextEncoder().encode(JSON.stringify(value)));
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
function withBytes(e: Engine, bytes: Uint8Array | Uint8ClampedArray, f: (p: number) => number) {
  const p = e._malloc(bytes.length || 1);
  if (!p) return { ok: false, error: "Not enough memory to open this file." };
  try {
    e.HEAPU8.set(bytes, p);
    return JSON.parse(e.UTF8ToString(f(p)));
  } finally {
    e._free(p);
  }
}
async function open(e: Engine, file: File): Promise<Result> {
  const buffer = await file.arrayBuffer();
  const head = new Uint8Array(buffer, 0, Math.min(12, buffer.byteLength));
  const ascii = String.fromCharCode(...head);
  const finished = (head[0] === 0xff && head[1] === 0xd8) || ascii.startsWith("\x89PNG") || ascii.slice(8, 12) === "WEBP";
  let manifest;
  if (finished) {
    let image: ImageBitmap;
    try {
      image = await createImageBitmap(new Blob([buffer]), { colorSpaceConversion: "default", imageOrientation: "from-image" });
    } catch {
      return { ok: false, error: "This picture is damaged or incomplete." };
    }
    const canvas = new OffscreenCanvas(image.width, image.height);
    const context = canvas.getContext("2d", { willReadFrequently: true })!;
    context.drawImage(image, 0, 0);
    const { data, width, height } = context.getImageData(0, 0, image.width, image.height);
    image.close();
    manifest = withBytes(e, data, (p) => e._dk_open_picture(p, width, height));
  } else {
    manifest = withBytes(e, new Uint8Array(buffer), (p) => e._dk_open(p, buffer.byteLength));
  }
  if (!manifest.ok) return { ok: false, error: manifest.error };
  return { ok: true, manifest, sha256: await sha256(buffer) };
}
async function run(e: Engine, m: Request): Promise<Result> {
  switch (m.type) {
    case "start":
      return { ok: true, profiles: profileHashes };
    case "wedge":
      return withString(e, m.process, (p) => e._dk_wedge(p));
    case "open":
      return open(e, m.file);
    case "render": {
      const r = withString(e, JSON.stringify(m.recipe), (p) => e._dk_render(p, m.longEdge, m.draft ? 1 : 0));
      if (!r.ok) return { ok: false, error: r.error };
      const at = e._dk_pixels();
      const pixels = new Uint8ClampedArray(e.HEAPU8.slice(at, at + r.width * r.height * 4).buffer);
      return { ok: true, render: r, picture: { width: r.width, height: r.height, pixels } };
    }
    case "frame": {
      const { ok, error, ...frame } = JSON.parse(e.UTF8ToString(e._dk_frame(m.width, m.height)));
      return ok ? { ok, frame } : { ok, error };
    }
  }
}
// One request at a time: opening a file awaits, and a render must not slip in between.
let queue: Promise<void> = Promise.resolve();
self.onmessage = (event: MessageEvent<{ id: number; request: Request }>) => {
  queue = queue.then(async () => {
    const { id, request } = event.data;
    let reply: Reply;
    try {
      const engine = await ready;
      const began = performance.now();
      const result = await run(engine, request);
      reply = { ...result, heapBytes: engine._dk_heap(), milliseconds: performance.now() - began };
    } catch (error) {
      const message = error instanceof Error ? error.message : String(error);
      reply = { ok: false, error: message, heapBytes: 0, milliseconds: 0 };
    }
    self.postMessage({ id, reply }, { transfer: reply.picture ? [reply.picture.pixels.buffer] : [] });
  });
};
