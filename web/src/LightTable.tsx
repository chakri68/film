import { useEffect, useRef, useState } from "react";
import { call } from "./engine";
import type { Recipe } from "./recipe";

// The negative by itself. `negative` names the one behind the newest print; `settled` is false while a setting moves.
export function LightTable(p: { recipe: Recipe; negative: string; settled: boolean; quickEdge: number; sharpEdge: number; onProblem: (text: string) => void }) {
  const canvas = useRef<HTMLCanvasElement>(null);
  const [bare, setBare] = useState<string>();
  const turn = useRef({ asked: 0, painted: 0 });
  const sharp = useRef("");
  async function draw(longEdge: number) {
    const mine = ++turn.current.asked;
    const r = await call({ type: "lightTable", recipe: p.recipe, longEdge });
    if (!canvas.current || mine < turn.current.painted) return; // closed, or a newer one is on the table
    if (!r.picture) return p.onProblem(`The negative could not be shown. ${r.error}`);
    turn.current.painted = mine;
    const { width, height, pixels } = r.picture, target = canvas.current;
    if (target.width !== width || target.height !== height) (target.width = width), (target.height = height);
    target.getContext("2d")!.putImageData(new ImageData(pixels, width, height), 0, 0);
    setBare(`rgb(${r.bareFilm!.map((v) => Math.round(v * 255)).join()})`);
  }
  // Only a new negative is drawn, so print settings change nothing here.
  useEffect(() => void draw(p.quickEdge), [p.negative]);
  useEffect(() => {
    const wanted = `${p.negative} ${p.sharpEdge}`;
    if (!p.settled || p.sharpEdge <= p.quickEdge || sharp.current === wanted) return;
    const timer = window.setTimeout(() => ((sharp.current = wanted), void draw(p.sharpEdge)), 120);
    return () => window.clearTimeout(timer);
  }, [p.negative, p.settled, p.sharpEdge]);
  return (
    <figure>
      <div className="table" hidden={!bare}>
        <canvas ref={canvas} aria-label="Negative on a light table" role="img" style={{ borderColor: bare, background: bare }} />
      </div>
      <figcaption id="table-status" role="status">{bare ? "The negative on a light table. Bright parts of the scene are dark here. The orange is in the film itself. Print settings do not change it." : "Laying the negative out…"}</figcaption>
    </figure>
  );
}
