import { recipeIn } from "./files";
import type { Negative } from "./Negatives";
import type { Recipe } from "./recipe";
import { sameNegative } from "./settings";

// Everything about the work on one photograph except the photograph itself, which is found again by its hash.
interface Project {
  schema: "darkroom-project@1";
  photo: { name: string; sha256: string };
  recipe: Recipe;
  negatives: Negative[];
  kept?: Recipe; // the print kept to compare with
}
// What a recipe, a picture with a recipe inside, or a project holds.
export interface Saved {
  what: "recipe" | "project";
  photoName?: string;
  recipe: Recipe;
  negatives: Negative[];
  kept?: Recipe;
}
const LIMIT = 200; // locked negatives

export const projectText = (photo: { name: string; sha256: string }, recipe: Recipe, negatives: Negative[], kept?: Recipe) =>
  JSON.stringify({ schema: "darkroom-project@1", photo: { name: photo.name, sha256: photo.sha256 }, recipe, negatives, kept } satisfies Project, null, 2);

const recipeFor = (r: Recipe, sha256: unknown) => r?.schemaVersion === 1 && typeof sha256 === "string" && r.source?.sha256 === sha256;
// Undefined when the file holds none of these, or a damaged one. The engine still has to check the values.
export async function readSaved(file: File): Promise<Saved | undefined> {
  try {
    const found = JSON.parse((await recipeIn(file)) ?? (file.size < 4e6 ? await file.text() : ""));
    if (found?.schema !== "darkroom-project@1") return recipeFor(found, found?.source?.sha256) ? { what: "recipe", recipe: found, negatives: [] } : undefined;
    const { photo, recipe, negatives, kept } = found as Project;
    const numbers = new Set(negatives.map((n) => n.number));
    const sound = [recipe, ...negatives.map((n) => n.recipe), ...(kept ? [kept] : [])].every((r) => recipeFor(r, photo.sha256));
    if (!sound || negatives.length > LIMIT || numbers.size !== negatives.length || ![...numbers].every((n) => Number.isSafeInteger(n) && n > 0)) return undefined;
    return { what: "project", photoName: String(photo.name), recipe, negatives: negatives.map(({ number, recipe }) => ({ number, recipe })), kept };
  } catch {
    return undefined;
  }
}
// Negatives already locked stay as they are. Others follow, with new numbers where theirs are taken.
export function merge(mine: Negative[], theirs: Negative[]): Negative[] {
  const all = [...mine];
  for (const n of theirs) {
    if (all.some((m) => sameNegative(m.recipe, n.recipe))) continue;
    all.push(all.some((m) => m.number === n.number) ? { ...n, number: Math.max(...all.map((m) => m.number), ...theirs.map((t) => t.number)) + 1 } : n);
  }
  return all;
}
