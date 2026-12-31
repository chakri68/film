import type { Recipe } from "./recipe";

export type Request =
  | { type: "start" }
  | { type: "wedge"; process: string }
  | { type: "open"; file: File }
  | { type: "render"; recipe: Recipe; longEdge: number; draft: boolean }
  // Simulated grain. A close-up of part of the frame [x, y, width, height] printed at longEdge, or the whole frame as a PNG.
  | { type: "closeUp"; recipe: Recipe; region: [number, number, number, number]; longEdge?: number }
  | { type: "fullSize"; recipe: Recipe };

export interface Picture {
  width: number;
  height: number;
  pixels: Uint8ClampedArray<ArrayBuffer>;
}
export interface Manifest {
  approximate?: boolean;
  camera?: { make: string; model: string; iso: number };
  sizes: { oriented: [number, number] };
  clipping: { fraction: number[] };
  warnings: string[];
  [key: string]: unknown;
}
export interface RenderInfo {
  width: number;
  height: number;
  draft: boolean;
  frame: [number, number]; // size of the photograph
  negative: string;
  negativePixels: string;
  print: string;
  printPixels: string;
  computed: string[];
  addedLight: number;
  outOfRangeShare: number;
}
export interface Progress {
  done: number;
  total: number;
  milliseconds: number; // since the first tile began
}
export interface Reply {
  ok: boolean;
  error?: string;
  profiles?: Record<string, string>; // file name to SHA-256
  rows?: Record<string, any>[];
  manifest?: Manifest;
  sha256?: string;
  picture?: Picture;
  render?: RenderInfo;
  file?: Blob;
  cancelled?: boolean;
  heapBytes: number; // the engine and its grain helpers
  milliseconds: number;
}
