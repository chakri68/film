import { GrainCrew } from "./crew";
import { finished } from "./files";
import { extrasOf, gainStops } from "./picture";
import type { Reply, Request } from "./protocol";
import { load, withBytes, withString, type Engine } from "./wasm";

type Result = Omit<Reply, "heapBytes" | "milliseconds">;

let profileHashes: Record<string, string> = {};
const ready = start();

async function sha256(data: BufferSource): Promise<string> {
  const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", data));
  return Array.from(digest, (b) => b.toString(16).padStart(2, "0")).join("");
}
async function start(): Promise<Engine> {
  const { engine, profiles } = await load();
  for (const [name, value] of Object.entries(JSON.parse(profiles)))
    profileHashes[name] = await sha256(new TextEncoder().encode(JSON.stringify(value)));
  return engine;
}
// Some browsers accept a wide canvas and still squeeze its colours into sRGB.
function keepsWideColour() {
  const context = new OffscreenCanvas(1, 1).getContext("2d", { colorSpace: "display-p3" })!;
  context.fillStyle = "color(display-p3 1 0 0)";
  context.fillRect(0, 0, 1, 1);
  const [r, g, b] = context.getImageData(0, 0, 1, 1, { colorSpace: "display-p3" }).data;
  return r > 250 && g < 5 && b < 5;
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
    const extras = extrasOf(buffer), wide = extras.wide && keepsWideColour(), colorSpace = wide ? "display-p3" : "srgb";
    const canvas = new OffscreenCanvas(image.width, image.height);
    const context = canvas.getContext("2d", { willReadFrequently: true, colorSpace })!;
    context.drawImage(image, 0, 0);
    const { data, width, height } = context.getImageData(0, 0, image.width, image.height, wide ? { colorSpace } : undefined);
    image.close();
    const map = await gainStops(extras, width, height);
    const stops = new Uint8Array(map?.stops.buffer ?? new ArrayBuffer(0));
    const g = e._malloc(stops.length || 1); // withBytes reports a lack of memory for the picture, which is far larger
    try {
      e.HEAPU8.set(stops, g);
      manifest = withBytes(e, data, (p) => e._dk_open_picture(p, width, height, wide ? 1 : 0, g, map?.width ?? 0, map?.height ?? 0, extras.gain?.offsetPlain ?? 0, extras.gain?.offsetHdr ?? 0));
    } finally {
      e._free(g);
    }
  } else {
    manifest = withBytes(e, new Uint8Array(buffer), (p) => e._dk_open(p, buffer.byteLength));
  }
  if (!manifest.ok) return { ok: false, error: manifest.error };
  return { ok: true, manifest, sha256: await sha256(buffer) };
}
const SAMPLES = 16; // film cells per pixel, converged in docs/phase-2a-report.md
let cancelBefore = 0;
const crew = new GrainCrew();
async function grain(e: Engine, id: number, m: Request & { type: "closeUp" | "fullSize" | "estimate" }): Promise<Result> {
  await new Promise((resolve) => setTimeout(resolve)); // lets a cancel that is already waiting in
  if (id < cancelBefore) return { ok: false, cancelled: true };
  const [x, y, w, h] = m.type === "closeUp" ? m.region : [0, 0, 0, 0]; // zeros mean the whole frame
  const longEdge = m.type === "closeUp" ? (m.longEdge ?? 0) : 0; // zero means the size of the photograph
  const negative = m.type === "closeUp" && !!m.negative;
  const fast = m.type !== "closeUp" && m.quick, recipe = JSON.stringify(m.recipe);
  const job = withString(e, recipe, (p) => e._dk_job_begin(p, longEdge, x, y, w, h, SAMPLES, negative ? 1 : 0, fast ? 1 : 0));
  if (!job.ok) return { ok: false, error: job.error };
  try {
    const deep = m.type !== "closeUp" && m.format === "tiff", look = { samples: SAMPLES, deep, negative, fast }, cancelled = () => id < cancelBefore;
    if (m.type === "estimate") {
      const milliseconds = await crew.estimate(e, recipe, look, job, cancelled), pixels = job.width * job.height;
      if (milliseconds === undefined) return { ok: false, cancelled: true };
      // The engine as it is now, and the finished picture: once as 16-bit values, or once as 8-bit ones and again to compress it.
      const memoryBytes = e._dk_heap() + crew.heapBytes + pixels * (deep ? 6 : 8);
      return { ok: true, estimate: { milliseconds, memoryBytes, ...(deep && { fileBytes: pixels * 6 }) } };
    }
    const sheet = await crew.render(e, recipe, look, job, cancelled, (progress) => self.postMessage({ id, progress }));
    if (!sheet) return { ok: false, cancelled: true };
    if (m.type === "closeUp") return { ok: true, picture: { width: sheet.width, height: sheet.height, pixels: new Uint8ClampedArray(sheet.bytes.buffer) } };
    return { ok: true, file: await finished(sheet, m.format, m.note) };
  } finally {
    if (m.type === "fullSize") e._dk_job_end(); // close-ups keep their light for the next one
  }
}
async function run(e: Engine, id: number, m: Request): Promise<Result> {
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
    case "lightTable": {
      const r = withString(e, JSON.stringify(m.recipe), (p) => e._dk_light_table(p, m.longEdge));
      if (!r.ok) return { ok: false, error: r.error };
      const at = e._dk_table_pixels();
      return { ok: true, bareFilm: r.bareFilm, picture: { width: r.width, height: r.height, pixels: new Uint8ClampedArray(e.HEAPU8.slice(at, at + r.width * r.height * 4).buffer) } };
    }
    case "marks": {
      const r = withString(e, JSON.stringify(m.recipe), (p) => e._dk_marks(p, m.longEdge));
      if (!r.ok) return { ok: false, error: r.error };
      const at = e._dk_mark_pixels();
      return { ok: true, marks: { width: r.width, height: r.height, shares: r.shares, kinds: e.HEAPU8.slice(at, at + r.width * r.height) } };
    }
    case "inspect": {
      const spot = withString(e, JSON.stringify(m.recipe), (p) => e._dk_inspect(p, m.longEdge, ...m.at));
      return spot.ok ? { ok: true, spot } : { ok: false, error: spot.error };
    }
    case "closeUp":
    case "fullSize":
    case "estimate":
      return grain(e, id, m);
  }
}
// One request at a time: opening a file awaits, and a render must not slip in between.
let queue: Promise<void> = Promise.resolve();
self.onmessage = (event: MessageEvent<{ id: number; request: Request; cancelBefore?: number }>) => {
  if (event.data.cancelBefore !== undefined) {
    cancelBefore = event.data.cancelBefore;
    return crew.wake();
  }
  queue = queue.then(async () => {
    const { id, request } = event.data;
    let reply: Reply;
    try {
      const engine = await ready;
      const began = performance.now();
      const result = await run(engine, id, request);
      reply = { ...result, heapBytes: engine._dk_heap() + crew.heapBytes, milliseconds: performance.now() - began };
    } catch (error) {
      const message = error instanceof Error ? error.message : String(error);
      reply = { ok: false, error: message, heapBytes: 0, milliseconds: 0 };
    }
    self.postMessage({ id, reply }, { transfer: reply.picture ? [reply.picture.pixels.buffer] : [] });
  });
};
