import type { Recipe } from "./recipe";

export type Request =
  | { type: "start" }
  | { type: "wedge"; process: string }
  | { type: "open"; file: File }
  | { type: "render"; recipe: Recipe; longEdge: number; draft: boolean }
  | { type: "frame"; width: number; height: number };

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
  negative: string;
  negativePixels: string;
  print: string;
  printPixels: string;
  computed: string[];
  addedLight: number;
  outOfRangeShare: number;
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
  frame?: { seconds: number; bufferBytes: number; checksum: number };
  heapBytes: number;
  milliseconds: number;
}
