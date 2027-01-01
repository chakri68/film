import type { Progress } from "./protocol";
import type { Engine } from "./wasm";

export interface Job {
  tiles: number;
  region: [number, number, number, number];
  width: number;
  height: number;
  light: [number, number];
}
// Film cells per pixel, 16-bit RGB instead of 8-bit RGBA, the negative instead of the print, and no single grains.
export interface Look {
  samples: number;
  deep: boolean;
  negative: boolean;
  fast: boolean;
}
export interface HelperTask {
  job: number;
  begin?: { recipe: string; look: Look; width: number; height: number; light: [number, number] };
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
  milliseconds?: number;
}
export interface Sheet {
  width: number;
  height: number;
  bytes: Uint8Array<ArrayBuffer>; // 8-bit RGBA, or 16-bit RGB when deep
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
  async render(e: Engine, recipe: string, look: Look, job: Job, cancelled: () => boolean, onProgress: (p: Progress) => void): Promise<Sheet | undefined> {
    const [left, top, width, height] = job.region, began = performance.now(), each = look.deep ? 6 : 4;
    const bytes = new Uint8Array(width * height * each);
    let done = 0;
    const finished = await this.run(e, recipe, look, job, Array.from({ length: job.tiles }, (_, i) => i), cancelled, ({ tile: [x, y, w, h], pixels }) => {
      for (let row = 0; row < h; row++) bytes.set(pixels!.subarray(row * w * each, (row + 1) * w * each), ((y - top + row) * width + x - left) * each);
      onProgress({ done: ++done, total: job.tiles, milliseconds: performance.now() - began });
    });
    return finished ? { width, height, bytes } : undefined;
  }
  // Expected milliseconds for the whole job, from real tiles spread over the frame.
  async estimate(e: Engine, recipe: string, look: Look, job: Job, cancelled: () => boolean): Promise<number | undefined> {
    if (!this.helpers.length) this.hire();
    const count = Math.min(job.tiles, (look.fast ? 3 : 12) * this.helpers.length);
    // Steps of the golden ratio cover rows and columns evenly.
    const tiles = [...new Set(Array.from({ length: count }, (_, i) => Math.floor((((i + 0.5) * 0.6180339887) % 1) * job.tiles)))];
    const times: number[] = [];
    // The first tiles also start the helpers, so they do not count.
    const warm = await this.run(e, recipe, look, job, tiles.slice(0, this.helpers.length), cancelled, () => {});
    if (!warm || !(await this.run(e, recipe, look, job, tiles, cancelled, (r) => times.push(r.milliseconds!)))) return undefined;
    return (times.reduce((a, b) => a + b, 0) / times.length) * (job.tiles / this.helpers.length);
  }
  // False when cancelled.
  private async run(e: Engine, recipe: string, look: Look, job: Job, tiles: number[], cancelled: () => boolean, onTile: (r: HelperResult) => void): Promise<boolean> {
    if (!this.helpers.length) this.hire();
    const id = ++this.job;
    let next = 0, done = 0;
    this.results = [];
    while (done < tiles.length) {
      if (cancelled()) return false;
      for (let round = 1; round <= QUEUED; round++)
        for (const helper of this.helpers) {
          if (next >= tiles.length || helper.queued >= round) continue;
          const patch = JSON.parse(e.UTF8ToString(e._dk_job_patch(tiles[next++])));
          if (!patch.ok) throw new Error(patch.error);
          const at = e._dk_job_patch_data(), bytes = 12 * patch.light[2] * patch.light[3];
          const logH = new Float32Array(e.HEAPU8.slice(at, at + bytes).buffer);
          const task: HelperTask = { job: id, tile: patch.tile, light: patch.light, logH };
          if (helper.job !== id) task.begin = { recipe, look, width: job.width, height: job.height, light: job.light };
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
        onTile(r);
        done++;
      }
    }
    return true;
  }
  // After a failure, start afresh next time.
  private dismiss() {
    for (const h of this.helpers) h.worker.terminate();
    this.helpers = [];
  }
}
