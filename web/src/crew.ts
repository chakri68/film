import type { Picture, Progress } from "./protocol";
import type { Engine } from "./wasm";

export interface Job {
  tiles: number;
  region: [number, number, number, number];
  width: number;
  height: number;
  light: [number, number];
}
export interface HelperTask {
  job: number;
  begin?: { recipe: string; samples: number; width: number; height: number; light: [number, number] };
  tile: number[];
  light: number[];
  logH: Float32Array<ArrayBuffer>;
}
export interface HelperResult {
  job: number;
  tile: number[];
  pixels?: Uint8Array<ArrayBuffer>;
  error?: string;
  heapBytes?: number;
}
const QUEUED = 2; // per helper, so none waits for its next patch

// Spreads the tiles of one job over several workers. Only small patches of light are sent, so the
// photograph is held once. Results do not depend on the number of helpers.
export class GrainCrew {
  private helpers: { worker: Worker; job: number; queued: number; heapBytes: number }[] = [];
  private job = 0;
  private notify = () => {};
  private results: HelperResult[] = [];

  get heapBytes() {
    return this.helpers.reduce((sum, h) => sum + h.heapBytes, 0);
  }
  wake() {
    this.notify();
  }
  private hire() {
    // One core is left for the page. More than eight gains little and costs memory.
    const count = Math.max(1, Math.min(8, (navigator.hardwareConcurrency || 2) - 1));
    for (let i = 0; i < count; i++) {
      const helper = { worker: new Worker(new URL("./helper.ts", import.meta.url), { type: "module" }), job: 0, queued: 0, heapBytes: 0 };
      helper.worker.onmessage = (e: MessageEvent<HelperResult>) => {
        helper.queued--;
        helper.heapBytes = e.data.heapBytes ?? helper.heapBytes;
        this.results.push(e.data);
        this.notify();
      };
      helper.worker.onerror = (e) => {
        this.results.push({ job: this.job, tile: [], error: `A grain worker stopped. ${e.message ?? ""}` });
        this.notify();
      };
      this.helpers.push(helper);
    }
  }
  // Undefined when cancelled. Throws when a tile fails.
  async render(e: Engine, recipe: string, samples: number, job: Job, cancelled: () => boolean, onProgress: (p: Progress) => void): Promise<Picture | undefined> {
    if (!this.helpers.length) this.hire();
    const id = ++this.job, [left, top, width, height] = job.region, began = performance.now();
    const pixels = new Uint8ClampedArray(width * height * 4);
    let next = 0, done = 0;
    this.results = [];
    while (done < job.tiles) {
      if (cancelled()) return undefined;
      for (let round = 1; round <= QUEUED; round++)
        for (const helper of this.helpers) {
          if (next >= job.tiles || helper.queued >= round) continue;
          const patch = JSON.parse(e.UTF8ToString(e._dk_job_patch(next++)));
          if (!patch.ok) throw new Error(patch.error);
          const at = e._dk_job_patch_data(), bytes = 12 * patch.light[2] * patch.light[3];
          const logH = new Float32Array(e.HEAPU8.slice(at, at + bytes).buffer);
          const task: HelperTask = { job: id, tile: patch.tile, light: patch.light, logH };
          if (helper.job !== id) task.begin = { recipe, samples, width: job.width, height: job.height, light: job.light };
          helper.job = id;
          helper.queued++;
          helper.worker.postMessage(task, [logH.buffer]);
        }
      if (!this.results.length) await new Promise<void>((resolve) => (this.notify = resolve));
      for (const r of this.results.splice(0)) {
        if (r.job !== id) continue; // left over from a cancelled job
        if (!r.pixels) {
          this.dismiss();
          throw new Error(r.error);
        }
        const [x, y, w, h] = r.tile;
        for (let row = 0; row < h; row++) pixels.set(r.pixels.subarray(row * w * 4, (row + 1) * w * 4), ((y - top + row) * width + x - left) * 4);
        done++;
      }
      onProgress({ done, total: job.tiles, milliseconds: performance.now() - began });
    }
    return { width, height, pixels };
  }
  // After a failure, start afresh next time.
  private dismiss() {
    for (const h of this.helpers) h.worker.terminate();
    this.helpers = [];
  }
}
