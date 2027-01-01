import type { Picture } from "./protocol";
import { CLOSE_UP, CLOSE_UP_FRAME } from "./recipe";

export type Place = [number, number, number, number]; // x, y, width, height
// How many times smaller photographs are enlarged for a close-up, so grain is always seen alike.
export const enlargement = (frame: [number, number]) => Math.max(1, CLOSE_UP_FRAME / Math.max(...frame));
// The part of the enlarged frame around a spot, given as fractions, with one pixel for each pixel of the screen.
export function placeAround(frame: [number, number], spot: [number, number], dots: number): Place {
  const by = enlargement(frame);
  const [w, h] = frame.map((side) => Math.min(Math.round(CLOSE_UP * Math.min(1.5, dots)), Math.floor(side * by)));
  const [x, y] = frame.map((side, i) => Math.round(spot[i] * side * by - (i ? h : w) / 2));
  return [x, y, w, h];
}
export const longEdge = (frame: [number, number]) => Math.round(Math.max(...frame) * enlargement(frame));
// The small preview, enlarged, stands in until the grain is ready.
export function standIn(target: HTMLCanvasElement, preview: HTMLCanvasElement, frame: [number, number], [x, y, w, h]: Place) {
  const [fw, fh] = frame.map((side) => side * enlargement(frame));
  const left = Math.min(Math.max(x, 0), fw - w), top = Math.min(Math.max(y, 0), fh - h);
  (target.width = w), (target.height = h);
  target.getContext("2d")!.drawImage(preview, (left / fw) * preview.width, (top / fh) * preview.height, (w / fw) * preview.width, (h / fh) * preview.height, 0, 0, w, h);
}
export function paint(target: HTMLCanvasElement | null, { width, height, pixels }: Picture) {
  if (!target) return;
  if (target.width !== width || target.height !== height) (target.width = width), (target.height = height);
  target.getContext("2d")!.putImageData(new ImageData(pixels, width, height), 0, 0);
}
