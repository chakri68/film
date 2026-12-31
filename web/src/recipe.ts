export interface Recipe {
  schemaVersion: 1;
  engineVersion: string;
  source: { sha256: string; balance: "tungsten" | "as-shot" };
  reconstruction: { highlights: "estimated" | "measured"; maxExtensionEV: number };
  fit: "contain";
  stock: "night-500t@1";
  exposureEV: number;
  process: "normal";
  print: {
    paper: "colour-paper@1";
    enlarger: "enlarger@1";
    calibration: "print-calibration@1";
    exposureEV: number;
    filterCMY: [number, number, number];
    view: "D50";
  };
  render: { longEdge: number; display: "display-optimised" | "print-proof"; output: "sRGB" };
  // What this recipe produced when it was saved.
  resolved?: { profiles: Record<string, string>; negative: string; print: string; printPixels: string };
}
export const LONG_EDGE = 1024;
export const freshRecipe = (sha256 = "", approximate = false): Recipe => ({
  schemaVersion: 1,
  engineVersion: "0.1.0",
  source: { sha256, balance: approximate ? "as-shot" : "tungsten" },
  reconstruction: { highlights: "estimated", maxExtensionEV: 3 },
  fit: "contain",
  stock: "night-500t@1",
  exposureEV: 0,
  process: "normal",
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
