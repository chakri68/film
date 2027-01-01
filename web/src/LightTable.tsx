import { useEffect, useRef, useState } from "react";
import { call, cancelGrain } from "./engine";
import type { Picture, Progress } from "./protocol";
import { CLOSE_UP, type Recipe } from "./recipe";
import { longEdge, paint, placeAround, standIn } from "./region";
import { film } from "./settings";

// The negative by itself, whole or close up. `negative` names the one behind the newest print; `settled` is false while
// a setting moves, and `made` is the last settled recipe.
export function LightTable(p: { recipe: Recipe; negative: string; settled: boolean; quickEdge: number; sharpEdge: number; onProblem: (text: string) => void;
  made?: Recipe; frame: [number, number]; dots: number; closeUp?: [number, number]; onCloseUp: (at: [number, number]) => void; note: (state?: Progress | "done") => string;
}) {
  const canvas = useRef<HTMLCanvasElement>(null);
  const [bare, setBare] = useState<string>();
  const turn = useRef({ asked: 0, painted: 0 });
  const sharp = useRef("");
  const grain = useRef<HTMLCanvasElement>(null);
  const [state, setState] = useState<Progress | "done">();
  const drawn = useRef<Promise<void>>(undefined); // the newest small one
  const finished = useRef<{ at?: [number, number]; width?: number; pictures: Map<string, Picture> }>({ pictures: new Map() }); // close-ups of this spot
  async function draw(longEdge: number) {
    const mine = ++turn.current.asked;
    const r = await call({ type: "lightTable", recipe: p.recipe, longEdge });
    if (!canvas.current || mine < turn.current.painted) return; // closed, or a newer one is on the table
    if (!r.picture) return p.onProblem(`The negative could not be shown. ${r.error}`);
    turn.current.painted = mine;
    paint(canvas.current, r.picture);
    setBare(`rgb(${r.bareFilm!.map((v) => Math.round(v * 255)).join()})`);
  }
  // Only a new negative is drawn, so print settings change nothing here.
  useEffect(() => void (drawn.current = draw(p.quickEdge)), [p.negative]);
  useEffect(() => {
    const wanted = `${p.negative} ${p.sharpEdge}`;
    if (!p.settled || p.closeUp || p.sharpEdge <= p.quickEdge || sharp.current === wanted) return;
    const timer = window.setTimeout(() => ((sharp.current = wanted), void draw(p.sharpEdge)), 120);
    return () => window.clearTimeout(timer);
  }, [p.negative, p.settled, p.sharpEdge, p.closeUp]);
  // Starts again after any change, as that stops the work, but a finished close-up is kept for as long as the film is the same.
  useEffect(() => {
    const { made, closeUp, frame, dots } = p;
    if (!closeUp || !made) return;
    let current = true;
    const place = placeAround(frame, closeUp, dots), width = place[2], key = film(made);
    if (finished.current.at !== closeUp || finished.current.width !== width) finished.current = { at: closeUp, width, pictures: new Map() };
    const { pictures } = finished.current;
    grain.current!.style.width = `${width / dots}px`; // never stretched
    void (async () => {
      let picture = pictures.get(key);
      if (!picture) {
        setState({ done: 0, total: 1, milliseconds: 0 });
        await drawn.current;
        if (!current) return;
        standIn(grain.current!, canvas.current!, frame, place);
        const r = await call({ type: "closeUp", recipe: made, region: place, longEdge: longEdge(frame), negative: true }, (progress) => current && setState(progress));
        if (!current || r.cancelled) return;
        if (!r.picture) return p.onProblem(r.error ?? "The close-up could not be made.");
        if (pictures.size >= 8) pictures.delete(pictures.keys().next().value!);
        pictures.set(key, (picture = r.picture));
      }
      paint(grain.current, picture);
      setState("done");
    })();
    return () => {
      current = false;
      cancelGrain();
    };
  }, [p.closeUp, p.made, p.dots]);
  return (
    <figure>
      <div className="table" hidden={!bare || !!p.closeUp}>
        <canvas ref={canvas} aria-label="Negative on a light table" role="img" title="Click for a close-up" style={{ borderColor: bare, background: bare }}
          onClick={(e) => {
            const box = e.currentTarget.getBoundingClientRect(), edge = e.currentTarget.clientLeft; // the border is not part of the picture
            const within = (v: number, side: number) => Math.min(1, Math.max(0, (v - edge) / (side - 2 * edge)));
            p.onCloseUp([within(e.clientX - box.left, box.width), within(e.clientY - box.top, box.height)]);
          }} />
      </div>
      {p.closeUp && <canvas ref={grain} className="actual" aria-label="Close-up of the negative" role="img" width={CLOSE_UP} height={CLOSE_UP} />}
      <figcaption id="table-status" role="status">{p.closeUp ? `The negative. ${p.note(state)}` : bare ? "The negative on a light table. Bright parts of the scene are dark here. The orange is in the film itself. Print settings do not change it." : "Laying the negative out…"}</figcaption>
    </figure>
  );
}
