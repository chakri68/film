import type { Reply, Request } from "./protocol";

const worker = new Worker(new URL("./worker.ts", import.meta.url), { type: "module" });
const waiting = new Map<number, (r: Reply) => void>();
let next = 0;
let stopped = "";
worker.onmessage = (e: MessageEvent<{ id: number; reply: Reply }>) => {
  waiting.get(e.data.id)?.(e.data.reply);
  waiting.delete(e.data.id);
};
worker.onerror = (e) => {
  stopped = `The engine stopped. ${e.message ?? ""} Reload the page.`;
  for (const resolve of waiting.values()) resolve({ ok: false, error: stopped, heapBytes: 0, milliseconds: 0 });
  waiting.clear();
};
export function call(request: Request): Promise<Reply> {
  if (stopped) return Promise.resolve({ ok: false, error: stopped, heapBytes: 0, milliseconds: 0 });
  const id = next++;
  return new Promise((resolve) => {
    waiting.set(id, resolve);
    worker.postMessage({ id, request });
  });
}
