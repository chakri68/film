export type Film = "night-500t" | "day-160d";
export interface Recipe {
  schemaVersion: 1;
  engineVersion: string;
  source: { sha256: string; balance: "tungsten" | "daylight" | "as-shot" }; // the light the film is made for, or the camera's
  reconstruction: { highlights: "estimated" | "measured"; maxExtensionEV: number; noise?: "estimated" | "measured" }; // none in older recipes, as measured
  fit: "contain";
  stock: `${Film}@1` | `${Film}-vivid@1`;
  exposureEV: number;
  process: "pull-one" | "normal" | "push-one";
  seed: number; // which piece of film
  print: {
    paper: "colour-paper@1";
    enlarger: "enlarger@1";
    calibration: "print-calibration@1" | "print-calibration-day-160d@1"; // one for each film
    exposureEV: number;
    filterCMY: [number, number, number];
    view: "D50";
  };
  render: { longEdge: number; display: "display-optimised" | "print-proof"; output: "sRGB" };
  // What this recipe produced when it was saved.
  resolved?: { profiles: Record<string, string>; negative: string; print: string; printPixels: string };
}
export const ENGINE = "0.8.1"; // raise whenever the same recipe would print differently
// Saved pictures carry their recipe after this mark, as its length, a colon and the JSON.
export const RECIPE_MARK = "darkroom-recipe:";
export type FileFormat = "jpeg" | "tiff" | "png";
export const LONG_EDGE = 1024; // while controls move, and for the record in a recipe
export const SHARP_EDGE = 2560; // the most for the print on screen, once settled
export const CLOSE_UP = 512;
export const CLOSE_UP_FRAME = 4000; // smaller pictures are enlarged to this long edge, so grain is always seen alike
export const SEED = 84217; // also used for recipes saved before grain existed
export const freshRecipe = (sha256 = "", approximate = false): Recipe => ({
  schemaVersion: 1,
  engineVersion: ENGINE,
  source: { sha256, balance: approximate ? "as-shot" : "tungsten" },
  reconstruction: { highlights: "estimated", maxExtensionEV: 3, noise: "estimated" },
  fit: "contain",
  stock: "night-500t@1",
  exposureEV: 0,
  process: "normal",
  seed: SEED,
  print: {
    paper: "colour-paper@1",
    enlarger: "enlarger@1",
    calibration: "print-calibration@1",
    exposureEV: 0,
    filterCMY: [0, 0, 0],
    view: "D50",
  },
  render: { longEdge: LONG_EDGE, display: "display-optimised", output: "sRGB" },
});
export const filmOf = (r: Recipe): Film => (r.stock.startsWith("day-160d") ? "day-160d" : "night-500t");
export const isVivid = (r: Recipe) => r.stock.endsWith("-vivid@1");
// Another film, colour or light. Each film has a light it is made for and a print calibration of its own.
export function load(r: Recipe, { film = filmOf(r), vivid = isVivid(r), matchCamera = r.source.balance === "as-shot" }): Recipe {
  const day = film === "day-160d";
  return {
    ...r,
    stock: `${film}${vivid ? "-vivid" : ""}@1`,
    source: { ...r.source, balance: matchCamera ? "as-shot" : day ? "daylight" : "tungsten" },
    print: { ...r.print, calibration: day ? "print-calibration-day-160d@1" : "print-calibration@1" },
  };
}
