import { useEffect, useRef, useState } from "react";
import { call } from "./engine";
import type { Recipe } from "./recipe";
import { stops } from "./settings";

const OFFSETS = [-1, -0.5, 0, 0.5, 1];

// One print in five bands, half a stop apart. `recipe` is missing while a setting is still moving.
export function TestStrip(p: { recipe?: Recipe; longEdge: number; onPick: (exposureEV: number) => void; onProblem: (text: string) => void }) {
  const canvas = useRef<HTMLCanvasElement>(null);
  const [bands, setBands] = useState<number[]>();
  const { recipe } = p;
  useEffect(() => {
    if (!recipe) return;
    let current = true;
    void (async () => {
      const centre = Math.min(2, Math.max(-2, recipe.print.exposureEV)); // the outer bands stay within the slider
      const exposures = OFFSETS.map((d) => centre + d);
      const pictures = [];
      for (const exposureEV of exposures) {
        const r = await call({ type: "render", recipe: { ...recipe, print: { ...recipe.print, exposureEV } }, longEdge: p.longEdge, draft: false });
        if (!current) return;
        if (!r.picture) return p.onProblem(`The test strip could not be made. ${r.error}`);
        pictures.push(r.picture);
      }
      const { width, height } = pictures[0], target = canvas.current!;
      (target.width = width), (target.height = height);
      const edge = (i: number) => Math.round((i * width) / OFFSETS.length);
      pictures.forEach(({ pixels }, i) => target.getContext("2d")!.putImageData(new ImageData(pixels, width, height), 0, 0, edge(i), 0, edge(i + 1) - edge(i), height));
      setBands(exposures);
    })();
    return () => {
      current = false;
    };
  }, [recipe]);
  return (
    <figure>
      <div className="strip" hidden={!bands}>
        <canvas ref={canvas} aria-label="Test strip" role="img" />
        <div>
          {bands?.map((ev) => (
            <button key={ev} type="button" aria-label={`Print exposure ${stops(ev)} EV`} onClick={() => p.onPick(ev)}>
              <span>{stops(ev)}</span>
            </button>
          ))}
        </div>
      </div>
      <figcaption id="strip-status" role="status">{bands ? "Print exposure in half stops. Click the band you like best." : "Making test strip…"}</figcaption>
    </figure>
  );
}
