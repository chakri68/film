import type { Progress, Reply, Request } from "./protocol";

const worker = new Worker(new URL("./worker.ts", import.meta.url), { type: "module" });
const waiting = new Map<number, { resolve: (r: Reply) => void; onProgress?: (p: Progress) => void }>();
let next = 0;
let stopped = "";
worker.onmessage = (e: MessageEvent<{ id: number; reply?: Reply; progress?: Progress }>) => {
  const { id, reply, progress } = e.data;
  if (progress) return waiting.get(id)?.onProgress?.(progress);
  waiting.get(id)?.resolve(reply!);
  waiting.delete(id);
};
const failed = (): Reply => ({ ok: false, error: stopped, heapBytes: 0, milliseconds: 0 });
worker.onerror = (e) => {
  stopped = `The engine stopped. ${e.message ?? ""} Reload the page.`;
  for (const w of waiting.values()) w.resolve(failed());
  waiting.clear();
};
export function call(request: Request, onProgress?: (p: Progress) => void): Promise<Reply> {
  if (stopped) return Promise.resolve(failed());
  const id = next++;
  return new Promise((resolve) => {
    waiting.set(id, { resolve, onProgress });
    worker.postMessage({ id, request });
  });
}
// Stops every close-up and full-size print asked for so far. Their calls answer with `cancelled`.
export const cancelGrain = () => worker.postMessage({ cancelBefore: next });
