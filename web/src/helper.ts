import type { HelperResult, HelperTask } from "./crew";
import { load, withBytes, withString } from "./wasm";

const ready = load();
let deep = false; // 16-bit RGB instead of 8-bit RGBA
let queue: Promise<void> = Promise.resolve();
self.onmessage = (event: MessageEvent<HelperTask>) => {
  queue = queue.then(async () => {
    const { job, begin, tile, light, logH } = event.data;
    const reply = (r: Partial<HelperResult>) => self.postMessage({ job, tile, ...r }, { transfer: r.pixels ? [r.pixels.buffer] : [] });
    try {
      const { engine: e } = await ready;
      if (begin) {
        const b = withString(e, begin.recipe, (p) => e._dk_helper_begin(p, begin.width, begin.height, begin.light[0], begin.light[1], begin.look.samples, begin.look.deep ? 1 : 0, begin.look.negative ? 1 : 0, begin.look.fast ? 1 : 0));
        if (!b.ok) return reply({ error: b.error });
        deep = begin.look.deep;
      }
      const [x, y, w, h] = tile, [lx, ly, lw, lh] = light;
      const began = performance.now();
      const r = withBytes(e, new Uint8Array(logH.buffer), (p) => e._dk_helper_tile(x, y, w, h, lx, ly, lw, lh, p));
      if (!r.ok) return reply({ error: r.error });
      const at = deep ? e._dk_helper_deep() : e._dk_helper_pixels();
      const pixels = e.HEAPU8.slice(at, at + w * h * (deep ? 6 : 4)) as Uint8Array<ArrayBuffer>;
      reply({ heapBytes: e._dk_heap(), milliseconds: performance.now() - began, pixels });
    } catch (error) {
      reply({ error: error instanceof Error ? error.message : String(error) });
    }
  });
};
