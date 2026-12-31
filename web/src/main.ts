import type { Reply, Request } from "./protocol";

const worker = new Worker(new URL("./worker.ts", import.meta.url), { type: "module" });
const waiting = new Map<number, (r: Reply) => void>();
let next = 0;
worker.onmessage = (e: MessageEvent<{ id: number; reply: Reply }>) => {
  waiting.get(e.data.id)?.(e.data.reply);
  waiting.delete(e.data.id);
};
worker.onerror = (e) => {
  status.textContent = `The engine stopped: ${e.message}. Reload the page.`;
};
function call(request: Request): Promise<Reply> {
  const id = next++;
  return new Promise((resolve) => {
    waiting.set(id, resolve);
    worker.postMessage({ id, request }, { transfer: request.type === "decode" ? [request.bytes] : [] });
  });
}
const $ = <T extends HTMLElement>(id: string) => document.getElementById(id) as T;
const status = $("status"), file = $<HTMLInputElement>("file"), frame = $<HTMLButtonElement>("frame");
const manifest = $("manifest"), preview = $<HTMLCanvasElement>("preview");
const mib = (n: number) => `${Math.round(n / 1048576)} MiB`;
const seconds = (ms: number) => `${(ms / 1000).toFixed(2)} s`;

async function begin() {
  const r = await call({ type: "wedge", process: "normal" });
  if (!r.ok || !r.rows) {
    status.textContent = `The engine could not start. ${r.error ?? ""}`;
    return;
  }
  const pixels = new Uint8ClampedArray(33 * 2 * 4).fill(255);
  r.rows.forEach((row, x) => {
    for (let c = 0; c < 3; c++) {
      pixels[x * 4 + c] = row.optimised[c] * 255;
      pixels[(33 + x) * 4 + c] = row.proof[c] * 255;
    }
  });
  $<HTMLCanvasElement>("wedge").getContext("2d")!.putImageData(new ImageData(pixels, 33, 2), 0, 0);
  file.disabled = frame.disabled = false;
  status.textContent = "Engine ready.";
}
file.onchange = async () => {
  const chosen = file.files?.[0];
  if (!chosen) return;
  status.textContent = "Reading file…";
  const r = await call({ type: "decode", bytes: await chosen.arrayBuffer() });
  preview.hidden = !r.preview;
  manifest.hidden = !r.ok;
  if (!r.ok) {
    status.textContent = `Could not open this file. ${r.error}`;
    return;
  }
  if (r.preview) {
    preview.width = r.preview.width;
    preview.height = r.preview.height;
    preview.getContext("2d")!.putImageData(new ImageData(r.preview.pixels, r.preview.width, r.preview.height), 0, 0);
  }
  manifest.textContent = JSON.stringify(r.manifest, null, 1);
  status.textContent = `Decoded in ${seconds(r.milliseconds)}. Engine memory ${mib(r.heapBytes)}.`;
};
frame.onclick = async () => {
  frame.disabled = true;
  status.textContent = "Rendering…";
  const r = await call({ type: "frame", width: 4080, height: 3072 });
  frame.disabled = false;
  status.textContent = r.ok ? `Rendered in ${seconds(r.milliseconds)}. Engine memory ${mib(r.heapBytes)}.` : `Render failed. ${r.error}`;
};
// Used by the browser tests.
Object.assign(window, { darkroomCall: call });
begin();
