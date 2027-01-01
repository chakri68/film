import { ENGINE, filmOf, isVivid, RECIPE_MARK, type Recipe } from "./recipe";

export const signed = (v: number, digits: number) => (Math.abs(v) < 1e-9 ? "0" : `${v > 0 ? "+" : "−"}${Math.abs(v).toFixed(digits)}`);
export const stops = (v: number) => {
  const sixths = Math.round(Math.abs(v) * 6), whole = Math.floor(sixths / 6), part = ["", "⅙", "⅓", "½", "⅔", "⅚"][sixths % 6];
  return sixths ? `${v > 0 ? "+" : "−"}${whole || !part ? whole : ""}${part}` : "0";
};
export const third = (v: number) => Math.round(v * 3) / 3;
export const sixth = (v: number) => Math.round(v * 6) / 6; // holds both the thirds of the slider's past and the halves of a test strip

export const FILM = [["night-500t", "Night 500T"], ["day-160d", "Day 160D"]] as const;
export const COLOUR = [["natural", "Natural"], ["vivid", "Vivid"]] as const;
export const NOISE = [["estimated", "Reduce"], ["measured", "As recorded"]] as const;
export const LIGHT = [["film", "As the film sees it"], ["as-shot", "Match camera"]] as const;
export const HIGHLIGHTS = [["estimated", "Estimate"], ["measured", "As recorded"]] as const;
export const DEVELOPMENT = [["pull-one", "Pull 1"], ["normal", "Normal"], ["push-one", "Push 1"]] as const;
export const DISPLAY = [["display-optimised", "Screen"], ["print-proof", "Paper proof"]] as const;
export const FORMATS = [["jpeg", "JPEG"], ["tiff", "TIFF"], ["png", "PNG"]] as const;
export const FORMAT_NOTES = {
  jpeg: "Small and opens everywhere.",
  tiff: "16-bit, for more editing. Large.",
  png: "8-bit, nothing lost to compression.",
};
export const MAKING = [["accurate", "Accurate"], ["quick", "Quick"]] as const;
export const MAKING_NOTES = {
  accurate: "Draws every grain, as in close-ups.",
  quick: "Approximate. Adds grain of the same strength and softness without drawing each one, so its pattern differs from close-ups.",
};
// What a saved picture says about itself. Plain ASCII, as the file formats require.
export function fileNote(r: Recipe, whole: boolean, quick: boolean) {
  const json = JSON.stringify(r).replace(/[^ -~]/g, (c) => `\\u${c.charCodeAt(0).toString(16).padStart(4, "0")}`);
  return `Simulated film print, Darkroom ${ENGINE}, shown as ${named(DISPLAY, r.render.display).toLowerCase()}, sRGB.${quick ? " Quick print with approximate grain." : ""}${whole ? `\n${RECIPE_MARK}${json.length}:${json}` : ""}`;
}
const named = (options: readonly (readonly [string, string])[], value: string) => options.find(([v]) => v === value)?.[1] ?? value;

const describe = (r: Recipe): [string, string][] => [
  ["Film", named(FILM, filmOf(r))],
  ["Colour", named(COLOUR, isVivid(r) ? "vivid" : "natural")],
  ["Light", named(LIGHT, r.source.balance === "as-shot" ? "as-shot" : "film")],
  ["Clipped highlights", named(HIGHLIGHTS, r.reconstruction.highlights)],
  ["Camera noise", named(NOISE, r.reconstruction.noise ?? "measured")],
  ["Highlight limit", `${r.reconstruction.maxExtensionEV} EV`],
  ["Film exposure", `${stops(r.exposureEV)} EV`],
  ["Development", named(DEVELOPMENT, r.process)],
  ["Grain pattern", String(r.seed)],
  ["Print exposure", `${stops(r.print.exposureEV)} EV`],
  ["Cyan", signed(r.print.filterCMY[0], 3)],
  ["Magenta", signed(r.print.filterCMY[1], 3)],
  ["Yellow", signed(r.print.filterCMY[2], 3)],
  ["Show as", named(DISPLAY, r.render.display)],
];
// The settings in which two recipes for one photograph differ, as shown to the user.
export function differences(a: Recipe, b: Recipe) {
  const other = describe(b);
  return describe(a).flatMap(([label, value], i) => (value === other[i][1] ? [] : [{ label, a: value, b: other[i][1] }]));
}

// Everything that shapes a negative, compared exactly. Print settings and the way of showing it are left out.
export const film = (r: Recipe) => JSON.stringify([r.source.balance, r.reconstruction.highlights, r.reconstruction.maxExtensionEV, r.reconstruction.noise ?? "measured", r.stock, r.exposureEV, r.process, r.seed]);
export const sameNegative = (a: Recipe, b: Recipe) => film(a) === film(b);
// One line for each negative: exposure, development, and whatever else is not the same in all of them.
export function filmNotes(all: Recipe[]) {
  const lists = all.map((r) => describe({ ...r, print: all[0].print, render: all[0].render }));
  return all.map((r, n) => {
    const others = lists[n].filter(([label, value], i) => label !== "Film exposure" && label !== "Development" && lists.some((list) => list[i][1] !== value));
    const developed = { "pull-one": "pulled 1 stop", normal: "normal", "push-one": "pushed 1 stop" }[r.process];
    const stock = others.filter(([label]) => label === "Film").map(([, value]) => value);
    return [...stock, `${stops(r.exposureEV)} EV`, developed, ...others.filter(([label]) => label !== "Film").map(([label, value]) => `${label.toLowerCase()}: ${value.toLowerCase()}`)].join(", ");
  });
}
