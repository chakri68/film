import { useCallback, useEffect, useRef, useState, type ReactNode } from "react";
import { call, cancelGrain } from "./engine";
import type { Manifest, Picture, Progress, RenderInfo } from "./protocol";
import { CLOSE_UP, CLOSE_UP_FRAME, ENGINE, freshRecipe, LONG_EDGE, SEED, type Recipe } from "./recipe";

interface Photo {
  name: string;
  sha256: string;
  manifest: Manifest;
}
const signed = (v: number, digits: number) => (Math.abs(v) < 1e-9 ? "0" : `${v > 0 ? "+" : "−"}${Math.abs(v).toFixed(digits)}`);
const stops = (v: number) => {
  const thirds = Math.round(Math.abs(v) * 3), whole = Math.floor(thirds / 3), part = ["", "⅓", "⅔"][thirds % 3];
  return thirds ? `${v > 0 ? "+" : "−"}${whole || !part ? whole : ""}${part}` : "0";
};
const third = (v: number) => Math.round(v * 3) / 3;

function save(blob: Blob, name: string) {
  const link = document.createElement("a");
  link.href = URL.createObjectURL(blob);
  link.download = name;
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 10_000);
}
function paint(target: HTMLCanvasElement | null, { width, height, pixels }: Picture) {
  if (!target) return;
  if (target.width !== width || target.height !== height) (target.width = width), (target.height = height);
  target.getContext("2d")!.putImageData(new ImageData(pixels, width, height), 0, 0);
}
function remaining({ done, total, milliseconds }: Progress) {
  if (milliseconds < 3000) return "";
  const seconds = (milliseconds / done) * (total - done) / 1000;
  return seconds > 90 ? `, about ${Math.round(seconds / 60)} min left` : `, about ${Math.max(5, Math.ceil(seconds / 5) * 5)} s left`;
}
const percent = (p: Progress) => `${Math.floor((100 * p.done) / p.total)}%${remaining(p)}`;
const stem = (name: string) => name.replace(/\.[^.]+$/, "");

export function App() {
  const [status, setStatus] = useState("Loading engine…");
  const [problem, setProblem] = useState("");
  const [photo, setPhoto] = useState<Photo>();
  const [recipe, setRecipe] = useState<Recipe>(() => freshRecipe());
  const [info, setInfo] = useState<RenderInfo>();
  const [made, setMade] = useState<Recipe>(); // settings behind the finished print on screen
  const [awaiting, setAwaiting] = useState<Recipe>(); // recipe whose photo is not open yet
  const [closeUp, setCloseUp] = useState<[number, number]>(); // centre, as fractions of the frame
  const [closeUpState, setCloseUpState] = useState<Progress | "done">();
  const [exporting, setExporting] = useState<Progress>();
  const closeUpCanvas = useRef<HTMLCanvasElement>(null);
  const [ready, setReady] = useState(false);
  const profiles = useRef<Record<string, string>>({});
  const canvas = useRef<HTMLCanvasElement>(null);
  const job = useRef<{ wanted?: { recipe: Recipe; draft: boolean }; busy: boolean }>({ busy: false });
  const settle = useRef<number>(undefined);

  // Only the newest settings are rendered. Anything superseded while the engine is busy is dropped.
  const render = useCallback(async (next: Recipe, draft: boolean) => {
    const state = job.current;
    state.wanted = { recipe: next, draft };
    if (state.busy) return;
    state.busy = true;
    while (state.wanted) {
      const { recipe: r, draft: d } = state.wanted;
      state.wanted = undefined;
      const reply = await call({ type: "render", recipe: r, longEdge: LONG_EDGE, draft: d });
      if (!reply.ok || !reply.picture || !reply.render) {
        setProblem(reply.error ?? "The print could not be made.");
        continue;
      }
      paint(canvas.current, reply.picture);
      setInfo(reply.render);
      setMade(d ? undefined : r);
      setStatus("Print ready.");
    }
    state.busy = false;
  }, []);

  const change = useCallback(
    (next: Recipe, moving = false) => {
      setRecipe(next);
      setProblem("");
      window.clearTimeout(settle.current);
      if (!photo) return;
      cancelGrain(); // or the new print would wait behind an outdated close-up
      void render(next, moving);
      if (moving) settle.current = window.setTimeout(() => void render(next, false), 180);
    },
    [photo, render],
  );

  useEffect(() => {
    void call({ type: "start" }).then((r) => {
      if (!r.ok) return setProblem(`The engine could not start. ${r.error}`);
      profiles.current = r.profiles ?? {};
      setReady(true);
      setStatus("Open a photograph to begin.");
    });
  }, []);

  const enlarged = info ? Math.max(1, CLOSE_UP_FRAME / Math.max(...info.frame)) : 1;

  // The close-up follows the settings: it restarts once a change has settled.
  useEffect(() => {
    if (!closeUp || !made || !info) return;
    let current = true;
    const [w, h] = info.frame.map((side) => Math.min(CLOSE_UP, Math.floor(side * enlarged)));
    const [x, y] = info.frame.map((side, i) => Math.round(closeUp[i] * side * enlarged - (i ? h : w) / 2));
    setCloseUpState({ done: 0, total: 1, milliseconds: 0 });
    // The grain-free preview, enlarged, stands in until the grain is ready.
    const target = closeUpCanvas.current, preview = canvas.current;
    if (target && preview) {
      const [fw, fh] = info.frame.map((side) => side * enlarged);
      const left = Math.min(Math.max(x, 0), fw - w), top = Math.min(Math.max(y, 0), fh - h);
      (target.width = w), (target.height = h);
      target.getContext("2d")!.drawImage(preview, (left / fw) * preview.width, (top / fh) * preview.height, (w / fw) * preview.width, (h / fh) * preview.height, 0, 0, w, h);
    }
    void call({ type: "closeUp", recipe: made, region: [x, y, w, h], longEdge: Math.round(Math.max(...info.frame) * enlarged) }, (p) => current && setCloseUpState(p)).then((r) => {
      if (!current || r.cancelled) return;
      if (r.picture) paint(closeUpCanvas.current, r.picture);
      else setProblem(r.error ?? "The close-up could not be made.");
      setCloseUpState("done");
    });
    return () => {
      current = false;
      cancelGrain();
    };
  }, [closeUp, made]); // info always changes together with made
  useEffect(() => {
    if (!closeUp) return;
    const close = (e: KeyboardEvent) => e.key === "Escape" && setCloseUp(undefined);
    window.addEventListener("keydown", close);
    return () => window.removeEventListener("keydown", close);
  }, [closeUp]);

  // A recipe only applies to the photo it was made from.
  const adopt = useCallback(
    async (opened: Recipe) => {
      const saved = { ...opened, engineVersion: ENGINE, seed: opened.seed ?? SEED };
      // The engine checks every value before the controls or the current print change.
      const checked = await call({ type: "render", recipe: saved, longEdge: LONG_EDGE, draft: false });
      if (!checked.ok) {
        setProblem(`The recipe was not applied. ${checked.error}`);
        return false;
      }
      const changed = Object.entries(saved.resolved?.profiles ?? {}).filter(([name, hash]) => profiles.current[name] !== hash);
      setAwaiting(undefined);
      setRecipe(saved);
      const reasons = [
        ...(changed.length ? [`with different profiles (${changed.map(([n]) => n).join(", ")})`] : []),
        ...(opened.engineVersion !== ENGINE ? ["by another version of the darkroom"] : []),
      ];
      setProblem(reasons.length ? `This recipe was saved ${reasons.join(" and ")}. The print will not match exactly.` : "");
      void render(saved, false);
      return true;
    },
    [render],
  );

  async function openPhoto(file: File) {
    setCloseUp(undefined);
    setStatus("Reading photograph…");
    setProblem("");
    const r = await call({ type: "open", file });
    if (!r.ok || !r.manifest) {
      setStatus(photo ? "Print ready." : "Open a photograph to begin.");
      setProblem(`Could not open ${file.name}. ${r.error}`);
      return;
    }
    setPhoto({ name: file.name, sha256: r.sha256!, manifest: r.manifest });
    if (awaiting && awaiting.source.sha256 === r.sha256) {
      if (await adopt(awaiting)) return;
      setAwaiting(undefined);
      const plain = freshRecipe(r.sha256, r.manifest.approximate);
      setRecipe(plain);
      return void render(plain, false);
    }
    const next = freshRecipe(r.sha256, r.manifest.approximate);
    setRecipe(next);
    if (awaiting) setProblem("This is not the photograph the recipe was made from, so the recipe was not applied.");
    void render(next, false);
  }
  async function openRecipe(file: File) {
    let saved: Recipe;
    try {
      saved = JSON.parse(await file.text());
      if (saved?.schemaVersion !== 1 || typeof saved.source?.sha256 !== "string") throw new Error();
    } catch {
      return setProblem(`${file.name} is not a darkroom recipe.`);
    }
    if (photo?.sha256 === saved.source.sha256) return void adopt(saved);
    setAwaiting(saved);
    setProblem("Now open the photograph this recipe was made from.");
  }
  function saveRecipe() {
    if (!info || !photo) return;
    const { negative, print, printPixels } = info;
    const saved: Recipe = { ...recipe, resolved: { profiles: profiles.current, negative, print, printPixels } };
    save(new Blob([JSON.stringify(saved, null, 2)], { type: "application/json" }), `${stem(photo.name)}.recipe.json`);
  }
  const savePrint = () => canvas.current?.toBlob((b) => b && photo && save(b, `${stem(photo.name)}-print.png`), "image/png");

  async function saveFullSize() {
    if (!photo || !made) return;
    setProblem("");
    setExporting({ done: 0, total: 1, milliseconds: 0 });
    const r = await call({ type: "fullSize", recipe: made }, setExporting);
    setExporting(undefined);
    if (r.file) save(r.file, `${stem(photo.name)}-print-full.png`);
    else if (!r.cancelled) setProblem(`The full-size print could not be made. ${r.error}`);
  }

  const { print } = recipe;
  const filter = (i: number, v: number) => print.filterCMY.map((old, k) => (k === i ? v : old)) as [number, number, number];
  const clipped = photo ? Math.max(...photo.manifest.clipping.fraction) : 0;
  const settled = !!info && made === recipe;
  const busy = !!exporting;
  const drawing = !!closeUp && (closeUpState !== "done" || !settled);

  return (
    <main>
      <section className="easel" aria-label="Print">
        <canvas
          ref={canvas} hidden={!info || !!closeUp} aria-label="Current print" role="img" title="Click for a close-up"
          onClick={(e) => {
            const box = e.currentTarget.getBoundingClientRect();
            if (settled && !busy) setCloseUp([(e.clientX - box.left) / box.width, (e.clientY - box.top) / box.height]);
          }}
        />
        {closeUp && (
          <figure>
            <canvas ref={closeUpCanvas} aria-label="Close-up with grain" role="img" width={CLOSE_UP} height={CLOSE_UP} />
            <figcaption id="close-up-status" role="status">
              {drawing ? `Developing grain${closeUpState && closeUpState !== "done" ? `, ${percent(closeUpState)}` : ""}` : enlarged > 1 ? `Enlarged ${enlarged.toFixed(1)} times, with grain.` : "Actual pixels, with grain."}
            </figcaption>
          </figure>
        )}
        {!info && <p className="empty">Open a RAW file. JPEG and PNG also work, with an approximate result.</p>}
      </section>
      <aside>
        <header>
          <h1>Darkroom</h1>
          <p id="status" role="status">{status === "Print ready." && !settled ? "Adjusting…" : status}</p>
          {problem && <p id="problem" role="alert">{problem}</p>}
          <div className="row">
            <FileButton id="photo" primary disabled={!ready || busy} onFile={openPhoto}>Open photo</FileButton>
            <FileButton id="recipe" disabled={!ready || busy} accept=".json" onFile={openRecipe}>Open recipe</FileButton>
          </div>
          {photo && (
            <p className="note" id="photo-info">
              {photo.name}, {photo.manifest.sizes.oriented.join(" × ")}
              {photo.manifest.approximate && ". A finished picture, not a RAW file, so its own tone and colour changes stay in the print"}.
            </p>
          )}
        </header>
        <fieldset disabled={!photo || busy}>
          <legend className="hidden">Print settings</legend>
          <section>
            <h2>Film</h2>
            <p className="note">Night 500T, balanced for tungsten light. An original synthetic stock.</p>
            <Choice
              label="Light" value={recipe.source.balance}
              options={[["tungsten", "Tungsten film"], ["as-shot", "Match camera"]]}
              onChange={(balance) => change({ ...recipe, source: { ...recipe.source, balance } })}
            />
            <Choice
              label="Clipped highlights" value={recipe.reconstruction.highlights}
              options={[["estimated", "Estimate"], ["measured", "As recorded"]]}
              onChange={(highlights) => change({ ...recipe, reconstruction: { ...recipe.reconstruction, highlights } })}
            />
            {photo && (
              <p className="note">
                {clipped > 0
                  ? `${(clipped * 100).toFixed(clipped < 0.001 ? 2 : 1)}% of the frame is clipped.${recipe.reconstruction.highlights === "estimated" ? " Its brightness is a guess, not a measurement." : " Glow around it will be too weak."}`
                  : "Nothing is clipped."}
              </p>
            )}
          </section>
          <section>
            <h2>Expose</h2>
            <Slider id="exposure" label="Film exposure" min={-5} max={5} step={1 / 3} value={recipe.exposureEV} show={(v) => `${stops(v)} EV`}
              onChange={(v, moving) => change({ ...recipe, exposureEV: third(v) }, moving)} />
          </section>
          <section>
            <h2>Develop</h2>
            <Choice
              label="Development" value={recipe.process}
              options={[["pull-one", "Pull 1"], ["normal", "Normal"], ["push-one", "Push 1"]]}
              onChange={(process) => change({ ...recipe, process })}
            />
            <p className="note">Pushing adds contrast and grain. Pulling reduces both. Synthetic settings, not a real lab process.</p>
          </section>
          <section>
            <h2>Print</h2>
            <Slider id="print-exposure" label="Print exposure" min={-3} max={3} step={1 / 3} value={print.exposureEV} show={(v) => `${stops(v)} EV`}
              hint="More exposure makes a darker print."
              onChange={(v, moving) => change({ ...recipe, print: { ...print, exposureEV: third(v) } }, moving)} />
            {(["Cyan", "Magenta", "Yellow"] as const).map((name, i) => (
              <Slider key={name} id={name.toLowerCase()} label={`${name} filter`} min={-0.5} max={0.5} step={0.025} value={print.filterCMY[i]} show={(v) => signed(v, 3)}
                onChange={(v, moving) => change({ ...recipe, print: { ...print, filterCMY: filter(i, Math.round(v * 1000) / 1000) } }, moving)} />
            ))}
            <button type="button" id="neutral" onClick={() => change({ ...recipe, print: { ...print, exposureEV: 0, filterCMY: [0, 0, 0] } })}>Reset print</button>
            <Choice
              label="Show as" value={recipe.render.display}
              options={[["display-optimised", "Screen"], ["print-proof", "Paper proof"]]}
              onChange={(display) => change({ ...recipe, render: { ...recipe.render, display } })}
            />
          </section>
        </fieldset>
        <footer>
          <button type="button" id="close-up" className="wide" disabled={!settled || busy} onClick={() => setCloseUp(closeUp ? undefined : [0.5, 0.5])}>
            {closeUp ? "Back to whole print" : "Close-up with grain"}
          </button>
          {exporting ? (
            <div className="row">
              <p id="export-status" role="status">Making full-size print, {percent(exporting)}</p>
              <button type="button" id="cancel" onClick={cancelGrain}>Cancel</button>
            </div>
          ) : (
            <button type="button" className="primary wide" id="save-full" disabled={!settled || drawing} onClick={saveFullSize}>Save full size</button>
          )}
          <div className="row">
            <button type="button" id="save-print" disabled={!settled} onClick={savePrint}>Save small</button>
            <button type="button" id="save-recipe" disabled={!settled} onClick={saveRecipe}>Save recipe</button>
          </div>
          <p className="note">Grain shows in close-ups and full-size prints, not in the small preview. Full size can take several minutes. Files stay on this computer.</p>
        </footer>
      </aside>
    </main>
  );
}

function FileButton(p: { id: string; children: ReactNode; onFile: (f: File) => void; disabled?: boolean; accept?: string; primary?: boolean }) {
  return (
    <label className={`button${p.primary ? " primary" : ""}${p.disabled ? " disabled" : ""}`}>
      {p.children}
      <input
        id={p.id} type="file" accept={p.accept} disabled={p.disabled}
        onChange={(e) => {
          const file = e.target.files?.[0];
          e.target.value = "";
          if (file) p.onFile(file);
        }}
      />
    </label>
  );
}
function Slider(p: { id: string; label: string; min: number; max: number; step: number; value: number; hint?: string; show: (v: number) => string; onChange: (v: number, moving: boolean) => void }) {
  return (
    <div className="slider">
      <label htmlFor={p.id}>{p.label}</label>
      <output htmlFor={p.id}>{p.show(p.value)}</output>
      <input
        id={p.id} type="range" min={Math.round(p.min / p.step)} max={Math.round(p.max / p.step)} step={1} value={Math.round(p.value / p.step)}
        aria-valuetext={p.show(p.value)} onChange={(e) => p.onChange(Number(e.target.value) * p.step, true)} onDoubleClick={() => p.onChange(0, false)}
      />
      {p.hint && <p className="note">{p.hint}</p>}
    </div>
  );
}
function Choice<T extends string>(p: { label: string; value: T; options: [T, string][]; onChange: (v: T) => void }) {
  return (
    <div className="choice" role="radiogroup" aria-label={p.label}>
      <span>{p.label}</span>
      <div>
        {p.options.map(([value, text]) => (
          <label key={value}>
            <input type="radio" name={p.label} value={value} checked={p.value === value} onChange={() => p.onChange(value)} />
            <span>{text}</span>
          </label>
        ))}
      </div>
    </div>
  );
}
