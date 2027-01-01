import { type Recipe } from "./recipe";
import { filmNotes, sameNegative } from "./settings";

// A locked negative never changes. `recipe` also holds the print last made from it.
export interface Negative {
  number: number;
  recipe: Recipe;
}
export const lock = (all: Negative[], recipe: Recipe): Negative[] => [...all, { number: Math.max(0, ...all.map((n) => n.number)) + 1, recipe }];
// Print settings are remembered only when they change on the negative itself, not when a slider passes over it.
export const follow = (all: Negative[], before: Recipe, now: Recipe) =>
  sameNegative(before, now) && all.some((n) => n.recipe !== now && sameNegative(n.recipe, now)) ? all.map((n) => (sameNegative(n.recipe, now) ? { ...n, recipe: now } : n)) : all;

export function Negatives(p: { all: Negative[]; recipe: Recipe; settled: boolean; onLock: () => void; onUnlock: (n: Negative) => void; onPick: (n: Negative) => void }) {
  const here = p.all.find((n) => sameNegative(n.recipe, p.recipe));
  const notes = filmNotes([...p.all.map((n) => n.recipe), p.recipe]);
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
            ? "This is a new negative, not locked yet. Click a locked one to print from it again."
            : "Locking keeps this negative, so you can try others and come back to it."}
      </p>
      {p.all.length > 0 && (
        <ul className="negatives" aria-label="Locked negatives">
          {p.all.map((n, i) => (
            <li key={n.number}>
              <button type="button" aria-current={n === here || undefined} onClick={() => p.onPick(n)}>
                <strong>Negative {n.number}</strong>
                <span>{notes[i]}</span>
              </button>
            </li>
          ))}
        </ul>
      )}
    </>
  );
}
