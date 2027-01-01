// Loads the WebAssembly engine. Used by the main worker and by the grain helpers.
export interface Engine {
  HEAPU8: Uint8Array;
  UTF8ToString(p: number): string;
  stringToNewUTF8(s: string): number;
  _malloc(n: number): number;
  _free(p: number): void;
  _dk_load_profiles(p: number): number;
  _dk_wedge(p: number): number;
  _dk_open(p: number, n: number): number;
  _dk_open_picture(p: number, w: number, h: number, wide: number, gain: number, gainW: number, gainH: number, offsetPlain: number, offsetHdr: number): number;
  _dk_render(recipe: number, longEdge: number, draft: number): number;
  _dk_light_table(recipe: number, longEdge: number): number;
  _dk_table_pixels(): number;
  _dk_marks(recipe: number, longEdge: number): number;
  _dk_mark_pixels(): number;
  _dk_inspect(recipe: number, longEdge: number, x: number, y: number): number;
  _dk_pixels(): number;
  _dk_job_begin(recipe: number, longEdge: number, x: number, y: number, w: number, h: number, samples: number, negative: number, fast: number): number;
  _dk_job_patch(index: number): number;
  _dk_job_patch_data(): number;
  _dk_job_end(): void;
  _dk_helper_begin(recipe: number, w: number, h: number, lightW: number, lightH: number, samples: number, sixteen: number, negative: number, fast: number): number;
  _dk_helper_tile(x: number, y: number, w: number, h: number, lx: number, ly: number, lw: number, lh: number, light: number): number;
  _dk_helper_pixels(): number;
  _dk_helper_deep(): number;
  _dk_heap(): number;
}

declare const __ENGINE_FILES__: string; // from vite.config.ts
const address = (file: string) => new URL(`/wasm/${file}?v=${__ENGINE_FILES__}`, self.location.origin).href;
export async function load(): Promise<{ engine: Engine; profiles: string }> {
  const { default: create } = await import(/* @vite-ignore */ address("darkroom.mjs"));
  const engine: Engine = await create({ locateFile: address });
  const profiles = await (await fetch(address("profiles.json"))).text();
  const loaded = withString(engine, profiles, (p) => engine._dk_load_profiles(p));
  if (!loaded.ok) throw new Error(loaded.error);
  return { engine, profiles };
}
export function withString(e: Engine, s: string, f: (p: number) => number) {
  const p = e.stringToNewUTF8(s);
  try {
    return JSON.parse(e.UTF8ToString(f(p)));
  } finally {
    e._free(p);
  }
}
export function withBytes(e: Engine, bytes: Uint8Array | Uint8ClampedArray, f: (p: number) => number) {
  const p = e._malloc(bytes.length || 1);
  if (!p) return { ok: false, error: "Not enough memory to open this file." };
  try {
    e.HEAPU8.set(bytes, p);
    return JSON.parse(e.UTF8ToString(f(p)));
  } finally {
    e._free(p);
  }
}
