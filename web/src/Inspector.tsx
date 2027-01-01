import type { Manifest, Place, Spot } from "./protocol";
import type { Recipe } from "./recipe";

const LAYERS = [
  { letter: "R", light: "Red", dye: "Cyan", colour: "#e66767" },
  { letter: "G", light: "Green", dye: "Magenta", colour: "#199e70" },
  { letter: "B", light: "Blue", dye: "Yellow", colour: "#3987e5" },
];
const inStops = (v: number) => `${v < -0.05 ? "−" : v > 0.05 ? "+" : ""}${Math.abs(v).toFixed(1)}`;

function film(s: Spot) {
  const at = s.film.place, mean = (s.light[0] + s.light[1] + s.light[2]) / 3;
  const level = mean < -3 ? "Far darker than mid grey" : mean < -0.5 ? "Darker than mid grey" : mean <= 0.5 ? "Close to mid grey" : mean <= 3 ? "Brighter than mid grey" : "Far brighter than mid grey";
  const all = (p: Place) => at.every((v) => v === p);
  return `${level}. ${
    all("straight") ? "The film records it evenly." : all("start") ? "Too little light for the film to record much." : all("end") ? "More light than the film can tell apart." : at.includes("start") ? "Some colours are too dark for the film to record well." : "Some colours are too bright for the film to tell apart."
  }`;
}
function paper(s: Spot) {
  const at = s.paper.place, all = (p: Place) => at.every((v) => v === p);
  return all("straight") ? "The paper shows it with full contrast." : all("start") ? "Little light gets through to the paper, so it stays near white." : all("end") ? "The paper is close to its darkest." : at.includes("start") ? "Some colours are fading to paper white." : "Some colours are near the paper's darkest.";
}

// The three layers on one characteristic curve chart. The table beside it holds the same values.
function CurveChart(p: { title: string; x: string; lines: [number, number][][]; at: number[]; dye: number[] }) {
  const W = 230, H = 156, left = 22, right = 8, top = 30, bottom = 32;
  const xs = p.lines.flat().map(([x]) => x), most = Math.ceil(Math.max(...p.lines.flat().map(([, y]) => y)));
  const lo = Math.min(...xs), hi = Math.max(...xs), step = hi - lo > 16 ? 5 : 3;
  const px = (x: number) => left + ((Math.min(hi, Math.max(lo, x)) - lo) / (hi - lo)) * (W - left - right), py = (y: number) => H - bottom - (y / most) * (H - top - bottom);
  const ticks = [];
  for (let t = Math.ceil(lo / step) * step; t <= hi; t += step) ticks.push(t);
  // Letters sit in a row above the curves, pushed apart where the layers nearly agree.
  const apart = 17, order = [0, 1, 2].sort((a, b) => p.at[a] - p.at[b]), letters = p.at.map(px);
  const middle = letters[order[1]] = Math.min(W - right - 8 - apart, Math.max(left + 8 + apart, letters[order[1]]));
  letters[order[0]] = Math.min(letters[order[0]], middle - apart), letters[order[2]] = Math.max(letters[order[2]], middle + apart);
  return (
    <figure className="curve">
      <svg viewBox={`0 0 ${W} ${H}`} role="img" aria-label={`${p.title}: ${LAYERS.map((l, c) => `${l.light.toLowerCase()} ${inStops(p.at[c])} stops`).join(", ")}`}>
        {Array.from({ length: most + 1 }, (_, y) => (
          <g key={y}>
            <line className="grid" x1={left} x2={W - right} y1={py(y)} y2={py(y)} />
            <text x={left - 5} y={py(y) + 3.5} textAnchor="end">{y}</text>
          </g>
        ))}
        {ticks.map((t) => <text key={t} x={px(t)} y={H - bottom + 13} textAnchor="middle">{t < 0 ? `−${-t}` : t > 0 ? `+${t}` : 0}</text>)}
        <text x={(left + W - right) / 2} y={H - 4} textAnchor="middle">{p.x}</text>
        {p.lines.map((line, c) => <polyline key={c} points={line.map(([x, y]) => `${px(x).toFixed(1)},${py(y).toFixed(1)}`).join(" ")} stroke={LAYERS[c].colour} />)}
        {p.lines.map((_, c) => (
          <g key={c} className="dot">
            <title>{`${LAYERS[c].light} layer: ${inStops(p.at[c])} stops, ${LAYERS[c].dye.toLowerCase()} dye ${p.dye[c].toFixed(2)}`}</title>
            <line x1={letters[c]} y1={15} x2={px(p.at[c])} y2={py(p.dye[c])} stroke={LAYERS[c].colour} />
            <circle cx={px(p.at[c])} cy={py(p.dye[c])} r={4} fill={LAYERS[c].colour} />
            <circle cx={letters[c]} cy={8} r={7.5} fill={LAYERS[c].colour} />
            <text x={letters[c]} y={11.5} textAnchor="middle">{LAYERS[c].letter}</text>
          </g>
        ))}
      </svg>
      <figcaption>{p.title}</figcaption>
    </figure>
  );
}

function approximations(recipe: Recipe, manifest: Manifest, outOfRange: number) {
  return [
    "All film and paper data is synthetic. It imitates no real product.",
    "The colour of light is a guess: many different lights give a camera the same three values.",
    ...(manifest.approximate ? ["This is a finished picture, so the camera's own tone and colour changes are still in it."] : []),
    ...(outOfRange > 0.0005 ? [`${(outOfRange * 100).toFixed(1)}% of the frame has colours too pure to match with a real light, so the nearest one is used.`] : []),
    recipe.reconstruction.highlights === "estimated" ? `Light lost to clipping is estimated, by at most ${recipe.reconstruction.maxExtensionEV} stops.` : "Light lost to clipping is not replaced.",
    ...(manifest.approximate ? [] : manifest.noise?.known && recipe.reconstruction.noise === "estimated" ? ["Camera noise is reduced by the strength the file states. Very faint texture can go with it."] : ["Camera noise is left in, so dark areas hold both noise and film grain."]),
    ...(recipe.stock === "night-500t@1" ? [] : ["Vivid colour is an experiment chosen by eye, not a measured film effect."]),
    ...(recipe.process === "normal" ? [] : ["Push and pull use made-up curves, not measured ones."]),
    `Grain pattern ${recipe.seed}. The preview shows its strength, not single grains.`,
  ];
}

export function Inspector(p: { spot?: Spot; recipe: Recipe; manifest: Manifest; outOfRange: number }) {
  const s = p.spot;
  if (!s) return <section className="inspector" aria-label="Inspector"><p className="note">Reading the spot…</p></section>;
  const [r, g, b] = s.print.rgb.map((v) => Math.round(v * 255));
  return (
    <section className="inspector" aria-label="Inspector">
      <div className="reading">
        <div className="result">
          <span className="swatch" style={{ background: `rgb(${r} ${g} ${b})` }} />
          <p>
            <strong id="spot-brightness">{(s.print.brightness * 100).toFixed(s.print.brightness < 0.1 ? 1 : 0)}% of paper white</strong>
            <span id="spot-rgb">RGB {r}, {g}, {b}</span>
          </p>
        </div>
        <p id="spot-story" role="status">
          {film(s)} {paper(s)}
          {s.clipped > 0.01 && ` ${s.clipped > 0.99 ? "All" : `${Math.round(s.clipped * 100)}%`} of this spot is clipped in the photograph${p.recipe.reconstruction.highlights === "estimated" ? ", so its light is partly a guess" : " and was brighter than shown"}.`}
        </p>
        <table>
          <thead>
            <tr><th scope="col">Layer</th><th scope="col">Light on film</th><th scope="col">Dye in negative</th><th scope="col">Light on paper</th><th scope="col">Dye in print</th></tr>
          </thead>
          <tbody>
            {LAYERS.map((l, c) => (
              <tr key={l.letter}>
                <th scope="row"><i style={{ background: l.colour }} />{l.light}</th>
                <td>{inStops(s.light[c])}</td><td>{s.film.dye[c].toFixed(2)}</td><td>{inStops(s.paper.light[c])}</td><td>{s.paper.dye[c].toFixed(2)}</td>
              </tr>
            ))}
          </tbody>
        </table>
        <p className="note">Light is in stops from mid grey. The red layer makes cyan dye, green makes magenta and blue makes yellow.</p>
      </div>
      <CurveChart title="Film" x="Light on film, stops" lines={s.curves.film} at={s.light} dye={s.film.dye} />
      <CurveChart title="Paper" x="Light on paper, stops" lines={s.curves.paper} at={s.paper.light} dye={s.paper.dye} />
      <details>
        <summary>What is approximate here</summary>
        <ul>{approximations(p.recipe, p.manifest, p.outOfRange).map((line) => <li key={line}>{line}</li>)}</ul>
      </details>
    </section>
  );
}
