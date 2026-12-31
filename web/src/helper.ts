import type { HelperResult, HelperTask } from "./crew";
import { load, withBytes, withString } from "./wasm";

const ready = load();
let queue: Promise<void> = Promise.resolve();
self.onmessage = (event: MessageEvent<HelperTask>) => {
  queue = queue.then(async () => {
    const { job, begin, tile, light, logH } = event.data;
    const reply = (r: Partial<HelperResult>) => self.postMessage({ job, tile, ...r }, { transfer: r.pixels ? [r.pixels.buffer] : [] });
    try {
      const { engine: e } = await ready;
      if (begin) {
        const b = withString(e, begin.recipe, (p) => e._dk_helper_begin(p, begin.width, begin.height, begin.light[0], begin.light[1], begin.samples));
        if (!b.ok) return reply({ error: b.error });
      }
      const [x, y, w, h] = tile, [lx, ly, lw, lh] = light;
      const r = withBytes(e, new Uint8Array(logH.buffer), (p) => e._dk_helper_tile(x, y, w, h, lx, ly, lw, lh, p));
      if (!r.ok) return reply({ error: r.error });
      const at = e._dk_helper_pixels();
      reply({ heapBytes: e._dk_heap(), pixels: e.HEAPU8.slice(at, at + w * h * 4) as Uint8Array<ArrayBuffer> });
    } catch (error) {
      reply({ error: error instanceof Error ? error.message : String(error) });
    }
  });
};
