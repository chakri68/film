import { useEffect, useRef } from "react";
import type { Marks } from "./protocol";

// Colours checked to stay apart for colour-blind eyes. The camera's marks are also striped.
const KINDS = [
  { name: "camera", colour: [213, 81, 129], text: "too bright for the camera. What was there is lost, whatever you set." },
  { name: "white", colour: [57, 135, 229], text: "pure white in this print. Less film exposure or more print exposure may bring detail back." },
  { name: "black", colour: [201, 133, 0], text: "pure black in this print. More film exposure or less print exposure may bring detail back." },
] as const;

// Drawn over the print, never into it, so saved pictures have no marks.
export function MarkLayer({ marks }: { marks: Marks }) {
  const canvas = useRef<HTMLCanvasElement>(null);
  useEffect(() => {
    const { width, height, kinds } = marks, target = canvas.current!, image = new ImageData(width, height);
    for (let i = 0; i < kinds.length; i++) {
      if (!kinds[i]) continue;
      const stripe = kinds[i] === 1 && ((i % width) + Math.floor(i / width)) % 8 < 3;
      image.data.set(stripe ? [255, 255, 255, 255] : [...KINDS[kinds[i] - 1].colour, 255], 4 * i);
    }
    (target.width = width), (target.height = height);
    target.getContext("2d")!.putImageData(image, 0, 0);
  }, [marks]);
  return <canvas ref={canvas} className="marks" aria-hidden="true" />;
}

const share = (v: number) => (v < 0.0001 ? "Less than 0.01%" : `${(v * 100).toFixed(v < 0.01 ? 2 : 1)}%`);
export function MarkLegend({ marks }: { marks: Marks }) {
  const found = KINDS.filter(({ name }) => marks.shares[name] > 0);
  return (
    <ul className="legend" id="marks-legend" aria-label="Missing detail">
      {found.map(({ name, text }) => <li key={name}><i className={`mark-${name}`} />{share(marks.shares[name])} is {text}</li>)}
      {!found.length && <li>Nothing is lost. Every part of the picture has detail.</li>}
    </ul>
  );
}
