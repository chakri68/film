import { useEffect, useRef } from "react";
import type { Picture } from "./protocol";
import type { Recipe } from "./recipe";
import { paint } from "./region";
import { differences, film, filmNotes, sameNegative } from "./settings";

// A locked negative never changes. `recipe` also holds the print last made from it.
export interface Negative {
  number: number;
  recipe: Recipe;
}
export const lock = (all: Negative[], recipe: Recipe): Negative[] => [...all, { number: Math.max(0, ...all.map((n) => n.number)) + 1, recipe }];
// Print settings are remembered only when they change on the negative itself, not when a slider passes over it.
export const follow = (all: Negative[], before: Recipe, now: Recipe) =>
  sameNegative(before, now) && all.some((n) => n.recipe !== now && sameNegative(n.recipe, now)) ? all.map((n) => (sameNegative(n.recipe, now) ? { ...n, recipe: now } : n)) : all;

// Small prints, by the film they are on. They are reduced from prints already made, so they cost the engine nothing.
export type Thumbs = ReadonlyMap<string, Picture>;
const SIDE = 240;
export function reduced(source: HTMLCanvasElement): Picture {
  const by = Math.min(1, SIDE / Math.max(source.width, source.height)), width = Math.max(1, Math.round(source.width * by)), height = Math.max(1, Math.round(source.height * by));
  const small = new OffscreenCanvas(width, height).getContext("2d")!;
  small.imageSmoothingQuality = "high";
  small.drawImage(source, 0, 0, width, height);
  return { width, height, pixels: small.getImageData(0, 0, width, height).data };
}
// Whether a finished print is the one a locked negative is remembered with, apart from the way of showing it.
export const isPrintOf = (n: Negative, made: Recipe) => differences(n.recipe, { ...made, render: n.recipe.render }).length === 0;

const find = (all: Negative[], recipe: Recipe) => all.find((n) => sameNegative(n.recipe, recipe));

export function LockControls(p: { all: Negative[]; recipe: Recipe; settled: boolean; onLock: () => void; onUnlock: (n: Negative) => void }) {
  const here = find(p.all, p.recipe);
  return (
    <>
      {here ? (
        <button type="button" id="unlock" className="wide" onClick={() => p.onUnlock(here)}>Unlock negative {here.number}</button>
      ) : (
        <button type="button" id="lock" className="wide" disabled={!p.settled} onClick={p.onLock}>Lock this negative</button>
      )}
      <p className="note" id="lock-note" role="status">
        {here
          ? `Printing from negative ${here.number}. Changing the light or the film starts a new negative and keeps this one.`
          : p.all.length
            ? "This is a new negative, not locked yet. Click a locked one under the print to go back to it."
            : "Locking keeps this negative, so you can try others and come back to it."}
      </p>
    </>
  );
}

function Thumb({ picture }: { picture?: Picture }) {
  const canvas = useRef<HTMLCanvasElement>(null);
  useEffect(() => void (picture && paint(canvas.current, picture)), [picture]);
  return <canvas ref={canvas} aria-hidden="true" />;
}
// The locked negatives beneath the print, each as the print last made from it.
export function ContactSheet(p: { all: Negative[]; thumbs: Thumbs; recipe: Recipe; disabled: boolean; onPick: (n: Negative) => void }) {
  const here = find(p.all, p.recipe), notes = filmNotes([...p.all.map((n) => n.recipe), p.recipe]);
  const list = useRef<HTMLUListElement>(null);
  useEffect(() => {
    list.current?.querySelector("[aria-current]")?.scrollIntoView({ block: "nearest", inline: "nearest" }); // newer browsers return a promise, which React must not get
  }, [here?.number]);
  return (
    <ul className="contact" aria-label="Locked negatives" ref={list}>
      {p.all.map((n, i) => (
        <li key={n.number}>
          <button type="button" aria-current={n === here || undefined} disabled={p.disabled} title={notes[i]} onClick={() => p.onPick(n)}>
            <Thumb picture={p.thumbs.get(film(n.recipe))} />
            <span><strong>Negative {n.number}</strong> <small>{notes[i]}</small></span>
          </button>
        </li>
      ))}
    </ul>
  );
}
