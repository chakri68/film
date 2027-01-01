import type { FileFormat, Recipe } from "./recipe";

export type Request =
  | { type: "start" }
  | { type: "wedge"; process: string }
  | { type: "open"; file: File }
  | { type: "render"; recipe: Recipe; longEdge: number; draft: boolean }
  // The negative by itself on a light table. The print settings play no part.
  | { type: "lightTable"; recipe: Recipe; longEdge: number }
  // Where detail is missing from the print.
  | { type: "marks"; recipe: Recipe; longEdge: number }
  // What happened at one spot of the print, x and y from 0 to 1.
  | { type: "inspect"; recipe: Recipe; longEdge: number; at: [number, number] }
  // Simulated grain. A close-up of part of the frame [x, y, width, height] printed at longEdge, or the whole frame as a file with a note inside. A close-up can show the negative instead.
  | { type: "closeUp"; recipe: Recipe; region: [number, number, number, number]; longEdge?: number; negative?: boolean }
  // `quick` leaves out the single grains, see docs/quick-prints.md.
  | { type: "fullSize"; recipe: Recipe; format: FileFormat; quick: boolean; note: string }
  // How long that would take and what it needs, from a sample of its tiles.
  | { type: "estimate"; recipe: Recipe; format: FileFormat; quick: boolean };

export interface Picture {
  width: number;
  height: number;
  pixels: Uint8ClampedArray<ArrayBuffer>;
}
export interface Marks {
  width: number;
  height: number;
  kinds: Uint8Array; // for each pixel: 0 none, 1 lost by the camera, 2 white in the print, 3 black in the print
  shares: { camera: number; white: number; black: number }; // of the frame
}
export interface Manifest {
  approximate?: boolean;
  wideColour?: boolean;
  noise?: { known: boolean }; // whether the file says how noisy the sensor was
  extraHighlightStops?: number; // recorded brightness beyond the plain picture
  camera?: { make: string; model: string; iso: number };
  sizes: { oriented: [number, number] };
  clipping: { fraction: number[] };
  balance?: { present: boolean; estimatedKelvin: number }; // of the light, as the camera judged it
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
export type Place = "start" | "straight" | "end"; // part of a characteristic curve
type Three = [number, number, number]; // red, green and blue layer
export interface Spot {
  clipped: number; // share of the spot
  light: Three; // on the film, in stops from mid grey
  film: { dye: Three; place: Place[] };
  paper: { light: Three; dye: Three; place: Place[] };
  print: { brightness: number; rgb: Three };
  curves: { film: [number, number][][]; paper: [number, number][][] };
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
  bareFilm?: [number, number, number]; // colour of film without a picture on the light table, 0 to 1
  marks?: Marks;
  spot?: Spot;
  file?: Blob;
  estimate?: { milliseconds: number; memoryBytes: number; fileBytes?: number };
  cancelled?: boolean;
  heapBytes: number; // the engine and its grain helpers
  milliseconds: number;
}
