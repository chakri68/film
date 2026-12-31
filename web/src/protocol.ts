export type Request =
  | { type: "wedge"; process: string }
  | { type: "decode"; bytes: ArrayBuffer }
  | { type: "frame"; width: number; height: number };

export interface WedgeRow {
  ev: number;
  exposure: number;
  negativeDensity: number[];
  printY: number;
  optimised: number[];
  proof: number[];
}
export interface Preview {
  width: number;
  height: number;
  pixels: Uint8ClampedArray<ArrayBuffer>;
}
export interface Reply {
  ok: boolean;
  error?: string;
  rows?: WedgeRow[];
  manifest?: Record<string, unknown>;
  preview?: Preview;
  frame?: { seconds: number; bufferBytes: number; checksum: number };
  heapBytes: number;
  milliseconds: number;
}
