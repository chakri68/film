import { useEffect, useLayoutEffect, useRef, useState } from "react";
import { call } from "./engine";
import type { Picture } from "./protocol";
import type { Recipe } from "./recipe";
import { stops, third } from "./settings";

const OFFSETS = [-2, -1, 0, 1, 2];
const GAP = 16, LABEL = 32; // CSS pixels, as in style.css

// The widest a print can be when all five share the room.
function widest(width: number, height: number, shape: number) {
  return Math.max(...[1, 2, 3, 4, 5].map((columns) => {
    const rows = Math.ceil(OFFSETS.length / columns);
    return Math.min((width - GAP * (columns - 1)) / columns, ((height - GAP * (rows - 1)) / rows - LABEL) * shape);
  }));
}

// The photograph on five pieces of film, a stop apart, all printed alike. `recipe` is missing while a setting is still moving.
export function Brackets(p: { recipe?: Recipe; longEdge: number; shape: number; onPick: (exposureEV: number) => void; onProblem: (text: string) => void }) {
  const sheet = useRef<HTMLDivElement>(null);
  const [exposures, setExposures] = useState<number[]>();
  const [size, setSize] = useState(0);
  const { recipe } = p;
  useLayoutEffect(() => {
    const figure = sheet.current!.parentElement!;
    const measure = () => setSize(Math.floor(Math.max(120, widest(figure.clientWidth, parseFloat(getComputedStyle(sheet.current!).maxHeight) || window.innerHeight, p.shape))));
    const observer = new ResizeObserver(measure);
    observer.observe(figure);
    window.addEventListener("resize", measure);
    measure();
    return () => (observer.disconnect(), window.removeEventListener("resize", measure));
  }, [p.shape]);
  useEffect(() => {
    if (!recipe) return;
    let current = true;
    void (async () => {
      const centre = Math.min(3, Math.max(-3, recipe.exposureEV)); // the outer ones stay within the slider
      const wanted = OFFSETS.map((d) => third(centre + d));
      const pictures: Picture[] = [];
      for (const exposureEV of wanted) {
        const r = await call({ type: "render", recipe: { ...recipe, exposureEV }, longEdge: p.longEdge, draft: false });
        if (!current) return;
        if (!r.picture) return p.onProblem(`The exposures could not be compared. ${r.error}`);
        pictures.push(r.picture);
      }
      // All at once, so that the sheet never mixes two settings.
      sheet.current!.querySelectorAll("canvas").forEach((target, i) => {
        const { width, height, pixels } = pictures[i];
        (target.width = width), (target.height = height);
        target.getContext("2d")!.putImageData(new ImageData(pixels, width, height), 0, 0);
      });
      setExposures(wanted);
    })();
    return () => {
      current = false;
    };
  }, [recipe]);
  const now = (ev?: number) => ev !== undefined && !!recipe && Math.abs(ev - recipe.exposureEV) < 0.01;
  return (
    <figure>
      <div className="brackets" ref={sheet} style={{ visibility: exposures ? "visible" : "hidden" }}>
        {OFFSETS.map((offset, i) => {
          const ev = exposures?.[i];
          return (
            <button key={offset} type="button" disabled={ev === undefined} aria-label={`Film exposure ${stops(ev ?? offset)} EV`} aria-current={now(ev) || undefined} style={{ width: size }} onClick={() => p.onPick(ev!)}>
              <canvas />
              <span>{stops(ev ?? offset)} EV{now(ev) && ", now"}</span>
            </button>
          );
        })}
      </div>
      <figcaption id="brackets-status" role="status">{exposures ? "One stop of film exposure apart, all printed the same way. Click the one you like best." : "Exposing five pieces of film…"}</figcaption>
    </figure>
  );
}
