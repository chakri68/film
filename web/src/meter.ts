import type { Spot } from "./protocol";
import { stops, third } from "./settings";

export interface Reading {
  ev?: number; // film exposure that puts the spot at mid grey; missing when the spot cannot be metered
  note: string;
}
const LIMIT = 5; // stops, as far as the exposure slider goes
const TINTS = [["reddish", "cyan"], ["greenish", "magenta"], ["bluish", "yellowish"]]; // more, or less, light on that layer

// Reads the green-sensitive layer, the closest of the three to brightness, as a light meter would.
export function meter(spot: Pick<Spot, "light" | "clipped">, exposureEV: number): Reading {
  if (spot.clipped > 0.1) return { note: "That spot was too bright for the camera to record, so it cannot be metered. Try another." };
  const wanted = exposureEV - spot.light[1];
  const ev = third(Math.min(LIMIT, Math.max(-LIMIT, wanted)));
  const mean = (spot.light[0] + spot.light[1] + spot.light[2]) / 3;
  const apart = spot.light.map((v) => v - mean), most = apart.reduce((best, v, i) => (Math.abs(v) > Math.abs(apart[best]) ? i : best), 0);
  const note = [
    Math.abs(wanted) > LIMIT + 1 / 6 ? `That spot needs more than the slider allows, so the exposure is at its limit of ${stops(ev)} EV.` : "Metered: that spot is now as bright as mid grey. If it is really white, add about 2 stops. If it is dark, take 1 or 2 away.",
    ...(Math.abs(apart[most]) > 0.4 ? [`In this light its colour is ${TINTS[most][apart[most] > 0 ? 0 : 1]}.`] : []),
  ];
  return { ev, note: note.join(" ") };
}
