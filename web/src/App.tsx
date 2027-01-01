import { type CSSProperties, useCallback, useEffect, useLayoutEffect, useRef, useState, type KeyboardEvent as KeyPress, type PointerEvent, type ReactNode } from "react";
import { call, cancelGrain } from "./engine";
import { Brackets } from "./Brackets";
import { Inspector } from "./Inspector";
import { LightTable } from "./LightTable";
import { MarkLayer, MarkLegend } from "./Marks";
import { keepOffline, startedWork } from "./offline";
import { meter, type Reading } from "./meter";
import { ContactSheet, follow, isPrintOf, lock, LockControls, reduced, type Negative, type Thumbs } from "./Negatives";
import type { Manifest, Marks, Picture, Progress, RenderInfo, Reply, Spot } from "./protocol";
import { merge, projectText, readSaved, type Saved } from "./project";
import { enlargement, longEdge, paint, placeAround, standIn } from "./region";
import { CLOSE_UP, ENGINE, freshRecipe, LONG_EDGE, SEED, SHARP_EDGE, filmOf, isVivid, load, type FileFormat, type Recipe } from "./recipe";
import { COLOUR, DEVELOPMENT, differences, DISPLAY, film as filmKey, fileNote, FILM, FORMAT_NOTES, FORMATS, HIGHLIGHTS, LIGHT, NOISE, signed, sixth, stops, third, MAKING, MAKING_NOTES } from "./settings";
import { TestStrip } from "./TestStrip";

interface Photo {
  name: string;
  sha256: string;
  manifest: Manifest;
}
interface Kept {
  recipe: Recipe;
  picture: Picture;
}
function save(blob: Blob, name: string) {
  const link = document.createElement("a");
  link.href = URL.createObjectURL(blob);
  link.download = name;
  link.click();
  setTimeout(() => URL.revokeObjectURL(link.href), 10_000);
}
function snapshot(source: HTMLCanvasElement): Picture {
  const { width, height } = source;
  return { width, height, pixels: source.getContext("2d")!.getImageData(0, 0, width, height).data };
}
function remaining({ done, total, milliseconds }: Progress) {
  if (milliseconds < 3000) return "";
  const seconds = (milliseconds / done) * (total - done) / 1000;
  return seconds > 90 ? `, about ${Math.round(seconds / 60)} min left` : `, about ${Math.max(5, Math.ceil(seconds / 5) * 5)} s left`;
}
// How many screen pixels one CSS pixel covers, and a reason to measure again when the window changes.
function useScreen() {
  const now = () => ({ dots: window.devicePixelRatio || 1, width: window.innerWidth, height: window.innerHeight });
  const [screen, setScreen] = useState(now);
  useEffect(() => {
    let timer = 0;
    const later = () => (window.clearTimeout(timer), (timer = window.setTimeout(() => setScreen(now()), 200)));
    window.addEventListener("resize", later);
    return () => (window.clearTimeout(timer), window.removeEventListener("resize", later));
  }, []);
  return screen;
}
const duration = (ms: number) => (ms > 90_000 ? `${Math.round(ms / 60_000)} minutes` : `${Math.max(5, Math.ceil(ms / 5000) * 5)} seconds`);
const megabytes = (bytes: number) => `${Math.round(bytes / 1e7) * 10} MB`;
const percent = (p: Progress) => `${Math.floor((100 * p.done) / p.total)}%${remaining(p)}`;
const stem = (name: string) => name.replace(/\.[^.]+$/, "");

// Whether a profile belongs to a film that a recipe does not use.
const otherFilm = (file: string, r: Recipe) => (filmOf(r) === "day-160d" ? /^(night-500t|print-calibration)\.json$/ : /day-160d\.json$/).test(file);
const UNTOUCHED = { past: [] as Recipe[], future: [] as Recipe[] }; // the next one to go to is last in each
const SAME_STEP = 800; // ms between moves of one slider that still count as one change

export function App() {
  const [status, setStatus] = useState("Loading engine…");
  const [problem, setProblem] = useState("");
  const [photo, setPhoto] = useState<Photo>();
  const [recipe, setRecipe] = useState<Recipe>(() => freshRecipe());
  const [info, setInfo] = useState<RenderInfo>();
  const [made, setMade] = useState<Recipe>(); // settings behind the finished print on screen
  const [awaiting, setAwaiting] = useState<Saved>(); // work whose photo is not open yet
  const [closeUp, setCloseUp] = useState<[number, number]>(); // centre, as fractions of the frame
  const [closeUpState, setCloseUpState] = useState<Progress | "done">();
  const [keptState, setKeptState] = useState<Progress | "done">();
  const [kept, setKept] = useState<Kept>(); // the print to compare with
  const [strip, setStrip] = useState(false);
  const [brackets, setBrackets] = useState(false);
  const [table, setTable] = useState(false); // the negative instead of the print
  const [inspecting, setInspecting] = useState<[number, number]>(); // the spot, as fractions of the frame
  const [spot, setSpot] = useState<Spot>();
  const [metering, setMetering] = useState<[number, number]>(); // where the keyboard would meter
  const [reading, setReading] = useState<Reading>();
  const [marking, setMarking] = useState(false); // show where detail is missing
  const [marks, setMarks] = useState<Marks & { recipe: Recipe }>();
  const latest = useRef(recipe);
  latest.current = recipe;
  const [history, setHistory] = useState(UNTOUCHED);
  const [negatives, setNegatives] = useState<Negative[]>([]); // locked ones of this photo
  const [thumbs, setThumbs] = useState<Thumbs>(new Map());
  const stored = useRef(""); // the locked negatives as last saved or opened
  const unsaved = negatives.length > 0 && JSON.stringify(negatives) !== stored.current;
  useEffect(() => {
    if (!unsaved) return;
    const ask = (e: BeforeUnloadEvent) => e.preventDefault(); // the browser then asks before it closes the page
    window.addEventListener("beforeunload", ask);
    return () => window.removeEventListener("beforeunload", ask);
  }, [unsaved]);
  const before = useRef(recipe);
  useEffect(() => {
    const was = before.current;
    before.current = recipe;
    setNegatives((all) => follow(all, was, recipe));
  }, [recipe]);
  const [saving, setSaving] = useState(false); // choosing how to save at full size
  const [format, setFormat] = useState<FileFormat>("jpeg");
  const [withRecipe, setWithRecipe] = useState(true);
  const [making, setMaking] = useState<"accurate" | "quick">("accurate"); // never changed but by the user
  const quick = making === "quick";
  const [estimate, setEstimate] = useState<Reply["estimate"]>();
  const [exporting, setExporting] = useState<Progress>();
  const closeUpCanvas = useRef<HTMLCanvasElement>(null);
  const keptCanvas = useRef<HTMLCanvasElement>(null);
  const keptCloseUpCanvas = useRef<HTMLCanvasElement>(null);
  const closeUps = useRef<{ at?: [number, number]; width?: number; pictures: Map<Recipe, Picture> }>({ pictures: new Map() }); // finished ones of the current spot
  const gesture = useRef({ what: "", at: 0, held: false });
  const [ready, setReady] = useState(false);
  const [offline, setOffline] = useState(false); // whether the app can open without internet
  const profiles = useRef<Record<string, string>>({});
  const canvas = useRef<HTMLCanvasElement>(null);
  const screen = useScreen();
  const sharpEdge = useRef(LONG_EDGE); // what the print on screen last needed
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

  const show = useCallback(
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
  const remember = (before: Recipe) => setHistory(({ past }) => ({ past: [...past.slice(-199), before], future: [] }));
  // One drag, or a quick run of key presses on one slider, is one step to undo.
  function change(next: Recipe, moving = false) {
    const what = differences(recipe, next).map((d) => d.label).join();
    const g = gesture.current, now = performance.now();
    if (what && !(moving && g.what === what && (g.held || now - g.at < SAME_STEP))) remember(recipe);
    if (what) (g.what = moving ? what : ""), (g.at = now);
    show(next, moving);
  }
  function travel(from: "past" | "future", to: "past" | "future") {
    const at = history[from].findLastIndex((r) => differences(r, recipe).length > 0);
    if (at < 0 || !photo || exporting) return;
    gesture.current.what = "";
    setHistory({ ...history, [from]: history[from].slice(0, at), [to]: [...history[to], recipe] });
    show(history[from][at]);
  }
  useEffect(() => {
    const press = () => (gesture.current.held = true), release = () => (gesture.current.held = false);
    const presses = ["pointerdown"], releases = ["pointerup", "pointercancel", "blur"];
    presses.forEach((n) => window.addEventListener(n, press));
    releases.forEach((n) => window.addEventListener(n, release));
    return () => {
      presses.forEach((n) => window.removeEventListener(n, press));
      releases.forEach((n) => window.removeEventListener(n, release));
    };
  }, []);
  useEffect(() => {
    const key = (e: KeyboardEvent) => {
      if (!(e.ctrlKey || e.metaKey) || e.altKey) return;
      const k = e.key.toLowerCase();
      if (k !== "z" && k !== "y") return;
      e.preventDefault();
      if (k === "y" || e.shiftKey) travel("future", "past");
      else travel("past", "future");
    };
    window.addEventListener("keydown", key);
    return () => window.removeEventListener("keydown", key);
  }); // always the newest settings

  useEffect(() => {
    void call({ type: "start" }).then((r) => {
      if (!r.ok) return setProblem(`The engine could not start. ${r.error}`);
      profiles.current = r.profiles ?? {};
      setReady(true);
      setStatus("Open a photograph to begin.");
    });
  }, []);

  useEffect(() => void keepOffline(() => setOffline(true)), []);

  const enlarged = info ? enlargement(info.frame) : 1;

  useLayoutEffect(() => {
    if (kept) paint(keptCanvas.current, kept.picture);
  }, [kept]);

  // The newest print of a locked negative is also its picture on the contact sheet.
  useEffect(() => {
    if (!made || !canvas.current || !negatives.some((n) => isPrintOf(n, made))) return;
    const picture = reduced(canvas.current);
    setThumbs((all) => new Map(all).set(filmKey(made), picture));
  }, [made, negatives]);

  // Once settled, the print is drawn again with one pixel for each pixel of the screen, so nothing is stretched.
  useEffect(() => {
    const target = canvas.current;
    if (!made || !target || closeUp || strip || brackets || table || exporting) return;
    const box = target.getBoundingClientRect();
    const needed = Math.round(Math.max(box.width, box.height) * screen.dots);
    // Beside a kept print both have the same size, as grain looks different at another.
    const edge = Math.min(SHARP_EDGE, kept ? Math.max(kept.picture.width, kept.picture.height) : needed);
    if (edge <= Math.max(LONG_EDGE, target.width, target.height)) return;
    sharpEdge.current = edge;
    let current = true;
    const timer = window.setTimeout(async () => {
      const r = await call({ type: "render", recipe: made, longEdge: edge, draft: false });
      if (current && !job.current.busy && r.picture) paint(target, r.picture);
    }, 120); // a quick run of key presses stays quick
    return () => {
      current = false;
      window.clearTimeout(timer);
    };
  }, [info, made, kept, closeUp, strip, brackets, table, inspecting, metering, exporting, screen]);

  // Close-ups follow the settings: they restart once a change has settled. The current print comes first.
  useEffect(() => {
    if (!closeUp || table || !made || !info) return;
    let current = true;
    const place = placeAround(info.frame, closeUp, screen.dots), w = place[2];
    if (closeUps.current.at !== closeUp || closeUps.current.width !== w) closeUps.current = { at: closeUp, width: w, pictures: new Map() };
    const { pictures } = closeUps.current;
    const prints = [{ recipe: made, target: closeUpCanvas.current, preview: canvas.current, report: setCloseUpState }];
    if (kept) prints.push({ recipe: kept.recipe, target: keptCloseUpCanvas.current, preview: keptCanvas.current, report: setKeptState });
    for (const { recipe, target, preview, report } of prints) {
      const finished = pictures.get(recipe);
      if (target) target.style.width = `${w / screen.dots}px`; // never stretched
      report(finished ? "done" : { done: 0, total: 1, milliseconds: 0 });
      if (finished) paint(target, finished);
      else if (target && preview) standIn(target, preview, info.frame, place);
    }
    void (async () => {
      for (const { recipe, target, report } of prints) {
        if (!pictures.has(recipe)) {
          const r = await call({ type: "closeUp", recipe, region: place, longEdge: longEdge(info.frame) }, (p) => current && report(p));
          if (!current || r.cancelled) return;
          if (r.picture) {
            if (pictures.size >= 8) pictures.delete(pictures.keys().next().value!);
            pictures.set(recipe, r.picture);
          } else setProblem(r.error ?? "The close-up could not be made.");
        }
        const picture = pictures.get(recipe);
        if (picture) paint(target, picture);
        report("done");
      }
    })();
    return () => {
      current = false;
      cancelGrain();
    };
  }, [closeUp, table, made, kept, screen.dots]); // info always changes together with made
  useEffect(() => {
    if ((!closeUp && !strip && !brackets && !table && !inspecting && !metering && !saving) || exporting) return;
    const close = (e: KeyboardEvent) => e.key === "Escape" && view({ table: table && !!closeUp }); // from a close-up back to the whole negative
    window.addEventListener("keydown", close);
    return () => window.removeEventListener("keydown", close);
  }, [closeUp, strip, brackets, table, inspecting, metering, saving, exporting]);
  // One way of looking at the print at a time.
  function view(to: { closeUp?: [number, number]; strip?: boolean; brackets?: boolean; table?: boolean; inspecting?: [number, number]; metering?: [number, number]; saving?: boolean }) {
    setCloseUp(to.closeUp);
    setStrip(!!to.strip);
    setBrackets(!!to.brackets);
    setTable(!!to.table);
    setInspecting(to.inspecting);
    setMetering(to.metering);
    setSaving(!!to.saving);
    if (!to.inspecting) setSpot(undefined);
  }
  // Times real tiles of the print that would be saved.
  useEffect(() => {
    setEstimate(undefined);
    if (!saving || !made) return;
    let current = true;
    void call({ type: "estimate", recipe: made, format, quick }).then((r) => {
      if (!current || r.cancelled) return;
      if (r.estimate) setEstimate(r.estimate);
      else setProblem(r.error ?? "The time could not be estimated.");
    });
    return () => {
      current = false;
      cancelGrain();
    };
  }, [saving, made, format, quick]);
  const looking = !!inspecting || !!metering;
  useEffect(() => {
    if (!looking) return;
    canvas.current?.focus({ preventScroll: true }); // ready for the arrow keys
    canvas.current?.scrollIntoView({ block: "nearest" }); // on a phone the button is far below the print
  }, [looking]);
  // Readings follow the spot and the finished print. While a setting moves, the last one stays.
  useEffect(() => {
    if (!inspecting || !made) return;
    let current = true;
    void call({ type: "inspect", recipe: made, longEdge: LONG_EDGE, at: inspecting }).then((r) => {
      if (!current) return;
      if (r.spot) setSpot(r.spot);
      else setProblem(r.error ?? "The spot could not be read.");
    });
    return () => {
      current = false;
    };
  }, [inspecting, made]);
  useEffect(() => {
    if (!marking || !made) return;
    let current = true;
    void call({ type: "marks", recipe: made, longEdge: LONG_EDGE }).then((r) => {
      if (!current) return;
      if (r.marks) setMarks({ ...r.marks, recipe: made });
      else setProblem(r.error ?? "Missing detail could not be marked.");
    });
    return () => {
      current = false;
    };
  }, [marking, made]);
  function point(e: PointerEvent<HTMLCanvasElement>) {
    const box = e.currentTarget.getBoundingClientRect();
    const within = (v: number) => Math.min(1, Math.max(0, v));
    setInspecting([within((e.clientX - box.left) / box.width), within((e.clientY - box.top) / box.height)]);
  }
  async function meterAt(at: [number, number]) {
    if (!made || made !== recipe) return;
    const r = await call({ type: "inspect", recipe: made, longEdge: LONG_EDGE, at });
    if (latest.current !== made) return; // a setting or the photo changed meanwhile
    if (!r.spot) return setProblem(r.error ?? "The spot could not be metered.");
    const found = meter(r.spot, made.exposureEV);
    setReading(found);
    if (found.ev === undefined) return; // another spot can be tried at once
    view({});
    change({ ...made, exposureEV: found.ev });
  }
  function nudge(e: KeyPress<HTMLCanvasElement>) {
    const way = ({ ArrowLeft: [-1, 0], ArrowRight: [1, 0], ArrowUp: [0, -1], ArrowDown: [0, 1] } as Record<string, number[]>)[e.key];
    const at = inspecting ?? metering;
    if (metering && (e.key === "Enter" || e.key === " ")) return e.preventDefault(), void meterAt(metering);
    if (!way || !at || !info) return;
    e.preventDefault();
    const pixels = e.shiftKey ? 50 : 5;
    (inspecting ? setInspecting : setMetering)(at.map((v, i) => Math.min(1, Math.max(0, v + (way[i] * pixels) / [info.width, info.height][i]))) as [number, number]);
  }

  // Saved work only applies to the photo it was made from. `mine` are the negatives locked so far.
  const adopt = useCallback(
    async (opened: Saved, mine: Negative[]) => {
      const current = (r: Recipe): Recipe => ({ ...r, engineVersion: ENGINE, seed: r.seed ?? SEED });
      const saved = current(opened.recipe), added = opened.negatives.map((n) => ({ ...n, recipe: current(n.recipe) }));
      // The engine checks every value before the controls or the current print change.
      const refused = (error?: string) => (setProblem(`The ${opened.what} was not applied. ${error}`), false);
      const small = new Map<string, Picture>();
      for (const n of added) {
        const checked = await call({ type: "render", recipe: n.recipe, longEdge: 240, draft: false });
        if (!checked.ok) return refused(`Negative ${n.number}: ${checked.error}`);
        small.set(filmKey(n.recipe), checked.picture!);
      }
      const keeping = opened.kept && current(opened.kept), again = keeping && (await call({ type: "render", recipe: keeping, longEdge: LONG_EDGE, draft: false }));
      if (again && !again.ok) return refused(`Kept print: ${again.error}`);
      const checked = await call({ type: "render", recipe: saved, longEdge: LONG_EDGE, draft: false });
      if (!checked.ok) return refused(checked.error);
      const changed = Object.entries(saved.resolved?.profiles ?? {}).filter(([name, hash]) => profiles.current[name] !== hash && !otherFilm(name, saved) && name !== "profile-provenance.json"); // that one only explains
      setAwaiting(undefined);
      window.clearTimeout(settle.current); // a slider let go a moment ago must not print its old settings afterwards
      setRecipe(saved);
      if (opened.what === "project") {
        const all = merge(mine, added);
        if (!mine.length) stored.current = JSON.stringify(all);
        setNegatives(all);
        setThumbs((now) => new Map([...small, ...now])); // those of negatives locked here are newer
        setKept(keeping && again?.picture ? { recipe: keeping, picture: again.picture } : undefined);
      }
      const reasons = [
        ...(changed.length ? [`with different profiles (${changed.map(([n]) => n).join(", ")})`] : []),
        ...([opened.recipe, ...opened.negatives.map((n) => n.recipe)].some((r) => r.engineVersion !== ENGINE) ? ["by another version of the darkroom"] : []),
      ];
      setProblem(reasons.length ? `This ${opened.what} was saved ${reasons.join(" and ")}. The print will not match exactly.` : "");
      void render(saved, false);
      return true;
    },
    [render],
  );

  async function openPhoto(file: File) {
    if (unsaved && !window.confirm("Your locked negatives are not saved. Opening another photograph removes them. Open it anyway?")) return;
    startedWork();
    setCloseUp(undefined);
    setSpot(undefined);
    setStatus("Reading photograph…");
    setProblem("");
    const r = await call({ type: "open", file });
    if (!r.ok || !r.manifest) {
      setStatus(photo ? "Print ready." : "Open a photograph to begin.");
      setProblem(`Could not open ${file.name}. ${r.error}`);
      return;
    }
    window.clearTimeout(settle.current);
    setHistory(UNTOUCHED);
    setNegatives([]);
    setThumbs(new Map());
    setKept(undefined);
    setStrip(false);
    setBrackets(false);
    setTable(false);
    setInspecting(undefined);
    setMetering(undefined);
    setReading(undefined);
    setSaving(false);
    setPhoto({ name: file.name, sha256: r.sha256!, manifest: r.manifest });
    if (awaiting && awaiting.recipe.source.sha256 === r.sha256) {
      if (await adopt(awaiting, [])) return;
      setAwaiting(undefined);
      const plain = freshRecipe(r.sha256, r.manifest.approximate);
      setRecipe(plain);
      return void render(plain, false);
    }
    const next = freshRecipe(r.sha256, r.manifest.approximate);
    setRecipe(next);
    if (awaiting) setProblem(`This is not the photograph the ${awaiting.what} was made from, so the ${awaiting.what} was not applied.`);
    void render(next, false);
  }
  async function openSaved(file: File) {
    startedWork();
    const saved = await readSaved(file);
    if (!saved) return setProblem(/\.json$/i.test(file.name) ? `${file.name} is not a darkroom recipe or project.` : `${file.name} has no darkroom recipe in it.`);
    if (photo?.sha256 === saved.recipe.source.sha256) {
      if (await adopt(saved, negatives)) remember(recipe);
      return;
    }
    setAwaiting(saved);
    setProblem(`Now open ${saved.photoName ? `${saved.photoName}, ` : ""}the photograph this ${saved.what} was made from.`);
  }
  // The settings of the print on screen, with what they gave.
  function resolved(): Recipe {
    const { negative, print, printPixels } = info!;
    return { ...recipe, resolved: { profiles: profiles.current, negative, print, printPixels } };
  }
  function saveRecipe() {
    if (!info || !photo) return;
    const saved = resolved();
    save(new Blob([JSON.stringify(saved, null, 2)], { type: "application/json" }), `${stem(photo.name)}.recipe.json`);
  }
  function saveProject() {
    if (!info || !photo) return;
    save(new Blob([projectText(photo, resolved(), negatives, kept?.recipe)], { type: "application/json" }), `${stem(photo.name)}.darkroom.json`);
    stored.current = JSON.stringify(negatives);
    setNegatives([...negatives]); // no longer unsaved
  }
  const savePrint = () => canvas.current?.toBlob((b) => b && photo && save(b, `${stem(photo.name)}-print.png`), "image/png");

  async function saveFullSize() {
    if (!photo || !made || !settled) return;
    setProblem("");
    setExporting({ done: 0, total: 1, milliseconds: 0 });
    const r = await call({ type: "fullSize", recipe: made, format, quick, note: fileNote(resolved(), withRecipe, quick) }, setExporting);
    setExporting(undefined);
    if (r.file) {
      save(r.file, `${stem(photo.name)}-print-full${quick ? "-quick" : ""}.${{ jpeg: "jpg", tiff: "tif", png: "png" }[format]}`);
      setSaving(false);
    }
    else if (!r.cancelled) setProblem(`The full-size print could not be made. ${r.error}`);
  }

  const keep = () => made && canvas.current && setKept({ recipe: made, picture: snapshot(canvas.current) });
  function swap() {
    if (!kept || !made || !canvas.current) return;
    keep();
    paint(canvas.current, kept.picture); // at once; the engine then confirms it
    change(kept.recipe);
  }

  const { print } = recipe;
  const filter = (i: number, v: number) => print.filterCMY.map((old, k) => (k === i ? v : old)) as [number, number, number];
  const clipped = photo ? Math.max(...photo.manifest.clipping.fraction) : 0;
  const contact = negatives.length > 0 && !inspecting; // the inspector needs the room
  const film = filmOf(recipe);
  // Only when the camera is sure enough: light between lamps and daylight suits either film.
  const light = photo?.manifest.balance?.present && recipe.source.balance !== "as-shot" ? photo.manifest.balance.estimatedKelvin : undefined;
  const unsuited = !light ? "" : film === "night-500t" && light > 4300 ? "The camera saw daylight here. Day 160D is made for it." : film === "day-160d" && light < 3700 ? "The camera saw lamplight here. Night 500T is made for it." : "";
  const settled = !!info && made === recipe;
  const busy = !!exporting;
  const drawing = !!closeUp && !table && (closeUpState !== "done" || (!!kept && keptState !== "done") || !settled);
  const apart = kept ? differences(kept.recipe, recipe) : [];
  const can = (way: "past" | "future") => !!photo && !busy && history[way].some((r) => differences(r, recipe).length > 0);
  const grainNote = (state: Progress | "done" | undefined) =>
    state !== "done" || !settled ? `Developing grain${state && state !== "done" ? `, ${percent(state)}` : ""}` : enlarged > 1 ? `Enlarged ${enlarged.toFixed(1)} times, with grain.` : "Actual pixels, with grain.";

  return (
    <main>
      <section
        className={`easel${inspecting ? " inspecting" : metering ? " metering" : ""}${contact ? " with-contact" : ""}`} aria-label="Print"
        style={info && ({ "--shape": info.width / info.height, "--most": `${info.frame[0] / screen.dots}px` } as CSSProperties)}
      >
        {strip && (
          <TestStrip
            recipe={made} longEdge={sharpEdge.current} onProblem={setProblem}
            onPick={(ev) => {
              view({});
              change({ ...recipe, print: { ...print, exposureEV: sixth(ev) } });
            }}
          />
        )}
        {brackets && info && (
          <Brackets
            recipe={made} longEdge={LONG_EDGE} shape={info.width / info.height} onProblem={setProblem}
            onPick={(ev) => {
              view({});
              change({ ...recipe, exposureEV: third(ev) });
            }}
          />
        )}
        {table && info && (
          <LightTable recipe={recipe} negative={info.negativePixels} settled={settled} quickEdge={LONG_EDGE} sharpEdge={sharpEdge.current} onProblem={setProblem}
            made={made} frame={info.frame} dots={screen.dots} closeUp={closeUp} onCloseUp={(at) => settled && !busy && view({ table: true, closeUp: at })} note={grainNote} />
        )}
        <div className={kept ? "prints pair" : "prints"} hidden={!info || strip || brackets || table}>
          {kept && (
            <figure>
              <canvas ref={keptCanvas} hidden={!!closeUp} aria-label="Kept print" role="img" />
              {closeUp && <canvas ref={keptCloseUpCanvas} className="actual" aria-label="Kept close-up with grain" role="img" width={CLOSE_UP} height={CLOSE_UP} />}
              <figcaption id="kept-caption">
                <strong>Kept</strong> {apart.map((d) => `${d.label} ${d.a}`).join(", ") || "Same settings"}
                {closeUp && <span>{grainNote(keptState)}</span>}
              </figcaption>
            </figure>
          )}
          <figure>
            <div className="sheet" hidden={!!closeUp}>
              <canvas
                ref={canvas} aria-label="Current print" role="img" title={looking ? undefined : "Click for a close-up"}
                tabIndex={looking ? 0 : undefined} aria-describedby={inspecting ? "inspect-help" : metering ? "meter-help" : undefined}
                onClick={(e) => {
                  const box = e.currentTarget.getBoundingClientRect();
                  const at: [number, number] = [(e.clientX - box.left) / box.width, (e.clientY - box.top) / box.height];
                  if (metering) void meterAt(at.map((v) => Math.min(1, Math.max(0, v))) as [number, number]);
                  else if (settled && !busy && !inspecting) view({ closeUp: at });
                }}
                onPointerDown={(e) => inspecting && e.button === 0 && (e.currentTarget.setPointerCapture(e.pointerId), point(e))}
                onPointerMove={(e) => inspecting && e.currentTarget.hasPointerCapture(e.pointerId) && point(e)}
                onKeyDown={nudge}
              />
              {marking && marks && settled && marks.recipe === made && <MarkLayer marks={marks} />}
              {(inspecting ?? metering) && <span className="marker" style={{ left: `${(inspecting ?? metering)![0] * 100}%`, top: `${(inspecting ?? metering)![1] * 100}%` }} />}
            </div>
            {closeUp && <canvas ref={closeUpCanvas} className="actual" aria-label="Close-up with grain" role="img" width={CLOSE_UP} height={CLOSE_UP} />}
            {(kept || closeUp || looking) && (
              <figcaption>
                {kept && <span id="now-caption"><strong>Now</strong> {apart.map((d) => `${d.label} ${d.b}`).join(", ") || "Change a setting to compare"}</span>}
                {inspecting && <span id="inspect-help">Click or drag on the print, or use the arrow keys.</span>}
                {metering && <span id="meter-help">Click something that should be mid grey, such as concrete, a grey wall or a grey card. Or move the ring with the arrow keys and press Enter.</span>}
                {closeUp && <span id="close-up-status" role="status">{grainNote(closeUpState)}</span>}
              </figcaption>
            )}
          </figure>
        </div>
        {contact && <ContactSheet all={negatives} thumbs={thumbs} recipe={recipe} disabled={busy} onPick={(n) => change({ ...n.recipe, render: recipe.render })} />}
        {inspecting && photo && <Inspector spot={spot} recipe={recipe} manifest={photo.manifest} outOfRange={info?.outOfRangeShare ?? 0} />}
        {!info && <p className="empty">Open a RAW file. JPEG and PNG also work, with an approximate result.</p>}
      </section>
      <aside>
        <header>
          <h1>Darkroom</h1>
          <p id="status" role="status">{status === "Print ready." && !settled ? "Adjusting…" : status}</p>
          {problem && <p id="problem" role="alert">{problem}</p>}
          <div className="row">
            <FileButton id="photo" primary disabled={!ready || busy} onFile={openPhoto}>Open photo</FileButton>
            <FileButton id="recipe" disabled={!ready || busy} accept=".json,.jpg,.jpeg,.tif,.tiff,.png" onFile={openSaved}>Open saved</FileButton>
          </div>
          <div className="row history">
            <button type="button" id="undo" title="Ctrl+Z" disabled={!can("past")} onClick={() => travel("past", "future")}>Undo</button>
            <button type="button" id="redo" title="Ctrl+Shift+Z" disabled={!can("future")} onClick={() => travel("future", "past")}>Redo</button>
          </div>
          {photo && (
            <p className="note" id="photo-info">
              {photo.name}, {photo.manifest.sizes.oriented.join(" × ")}
              {photo.manifest.approximate && ". A finished picture, not a RAW file, so its own tone and colour changes stay in the print"}.
              {(photo.manifest.extraHighlightStops ?? 0) > 0.05 && ` It holds HDR highlights, up to ${photo.manifest.extraHighlightStops!.toFixed(1)} stops brighter, and the film sees them.`}
            </p>
          )}
        </header>
        <fieldset disabled={!photo || busy}>
          <legend className="hidden">Print settings</legend>
          <section>
            <h2>Film</h2>
            <Choice label="Film" value={film} options={FILM} onChange={(film) => change(load(recipe, { film }))} />
            <p className="note">
              {film === "day-160d" ? "For sunlight and flash. Fine grain and clear contrast. Lamps turn golden." : "For lamps at night. Gentle contrast, more grain, and a glow around lights. Daylight turns blue."} An original synthetic film.
            </p>
            {unsuited && <p className="note" id="film-hint"><strong>{unsuited}</strong></p>}
            <Choice
              label="Colour" value={isVivid(recipe) ? "vivid" : "natural"}
              options={COLOUR}
              onChange={(colour) => change(load(recipe, { vivid: colour === "vivid" }))}
            />
            <p className="note">{isVivid(recipe) ? "Stronger reds, blues and neon. Lamplit skin turns more orange." : "Gentle colours, kind to skin."}</p>
            <Choice
              label="Light" value={recipe.source.balance === "as-shot" ? "as-shot" : "film"}
              options={LIGHT}
              onChange={(light) => change(load(recipe, { matchCamera: light === "as-shot" }))}
            />
          </section>
          <section>
            <h2>Expose</h2>
            <Slider id="exposure" label="Film exposure" min={-5} max={5} step={1 / 3} value={recipe.exposureEV} show={(v) => `${stops(v)} EV`}
              onChange={(v, moving) => change({ ...recipe, exposureEV: third(v) }, moving)} />
            <button type="button" id="brackets" className="wide" disabled={!brackets && !settled} onClick={() => view({ brackets: !brackets })}>
              {brackets ? "Close the comparison" : "Compare five exposures"}
            </button>
            <button type="button" id="meter" className="wide" disabled={!metering && !settled} onClick={() => (setReading(undefined), view({ metering: metering ? undefined : [0.5, 0.5] }))}>
              {metering ? "Stop metering" : "Meter from a grey spot"}
            </button>
            <p className="note" id="meter-note" role="status">{reading && (reading.ev === undefined ? metering : reading.ev === recipe.exposureEV) ? reading.note : ""}</p>
            <label className="check"><input type="checkbox" id="marking" checked={marking} onChange={(e) => setMarking(e.target.checked)} /> Mark missing detail</label>
            {marking && marks && photo && <MarkLegend marks={marks} />}
          </section>
          <section>
            <h2>Develop</h2>
            <Choice
              label="Development" value={recipe.process}
              options={DEVELOPMENT}
              onChange={(process) => change({ ...recipe, process })}
            />
            <p className="note">Pushing adds contrast and grain. Pulling reduces both. Synthetic settings, not a real lab process.</p>
            <button type="button" id="table" className="wide" disabled={!table && !settled} onClick={() => view({ table: !table, closeUp })}>
              {table ? "Back to the print" : "View the negative"}
            </button>
            <LockControls
              all={negatives} recipe={recipe} settled={settled}
              onLock={() => setNegatives(lock(negatives, recipe))}
              onUnlock={(n) => setNegatives(negatives.filter((other) => other !== n))}
            />
          </section>
          <section>
            <h2>Print</h2>
            <Slider id="print-exposure" label="Print exposure" min={-3} max={3} step={1 / 6} value={print.exposureEV} show={(v) => `${stops(v)} EV`}
              hint="More exposure makes a darker print."
              onChange={(v, moving) => change({ ...recipe, print: { ...print, exposureEV: sixth(v) } }, moving)} />
            <button type="button" id="strip" className="wide" disabled={!strip && !settled} onClick={() => view({ strip: !strip })}>
              {strip ? "Close test strip" : "Make test strip"}
            </button>
            {(["Cyan", "Magenta", "Yellow"] as const).map((name, i) => (
              <Slider key={name} id={name.toLowerCase()} label={`${name} filter`} min={-0.5} max={0.5} step={0.025} value={print.filterCMY[i]} show={(v) => signed(v, 3)}
                onChange={(v, moving) => change({ ...recipe, print: { ...print, filterCMY: filter(i, Math.round(v * 1000) / 1000) } }, moving)} />
            ))}
            <button type="button" id="neutral" onClick={() => change({ ...recipe, print: { ...print, exposureEV: 0, filterCMY: [0, 0, 0] } })}>Reset print</button>
            <Choice
              label="Show as" value={recipe.render.display}
              options={DISPLAY}
              onChange={(display) => change({ ...recipe, render: { ...recipe.render, display } })}
            />
          </section>
          <section>
            <h2>Camera file</h2>
            <Choice
              label="Clipped highlights" value={recipe.reconstruction.highlights}
              options={HIGHLIGHTS}
              onChange={(highlights) => change({ ...recipe, reconstruction: { ...recipe.reconstruction, highlights } })}
            />
            {photo && (
              <p className="note">
                {clipped > 0
                  ? `${(clipped * 100).toFixed(clipped < 0.001 ? 2 : 1)}% of the frame is clipped.${recipe.reconstruction.highlights === "estimated" ? " Its brightness is a guess, not a measurement." : " Glow around it will be too weak."}`
                  : "Nothing is clipped."}
              </p>
            )}
            {photo?.manifest.noise?.known && (
              <Choice
                label="Camera noise" value={recipe.reconstruction.noise ?? "measured"}
                options={NOISE}
                onChange={(noise) => change({ ...recipe, reconstruction: { ...recipe.reconstruction, noise } })}
              />
            )}
          </section>
        </fieldset>
        <footer>
          <button type="button" id="close-up" className="wide" disabled={!settled || busy} onClick={() => view({ table, closeUp: closeUp ? undefined : inspecting ?? [0.5, 0.5] })}>
            {closeUp ? `Back to whole ${table ? "negative" : "print"}` : "Close-up with grain"}
          </button>
          <button type="button" id="inspect" className="wide" disabled={!inspecting && (!settled || busy)} onClick={() => view({ inspecting: inspecting ? undefined : closeUp ?? [0.5, 0.5] })}>
            {inspecting ? "Close inspector" : "Inspect a spot"}
          </button>
          {kept ? (
            <div className="row">
              <button type="button" id="swap" disabled={!settled || busy} onClick={swap}>Swap</button>
              <button type="button" id="stop-comparing" disabled={busy} onClick={() => setKept(undefined)}>Stop comparing</button>
            </div>
          ) : (
            <button type="button" id="keep" className="wide" disabled={!settled || busy} onClick={() => (setStrip(false), setBrackets(false), setTable(false), setMetering(undefined), keep())}>Keep this print to compare</button>
          )}
          {exporting ? (
            <div className="row">
              <p id="export-status" role="status">Making {quick ? "quick " : ""}full-size print, {percent(exporting)}</p>
              <button type="button" id="cancel" onClick={cancelGrain}>Cancel</button>
            </div>
          ) : saving && photo ? (
            <section id="saving" aria-label="Save full size">
              <Choice label="File type" value={format} options={FORMATS} onChange={setFormat} />
              <p className="note">{FORMAT_NOTES[format]}</p>
              <Choice label="Grain" value={making} options={MAKING} onChange={setMaking} />
              <p className="note" id="making-note">{MAKING_NOTES[making]}</p>
              <label className="check"><input type="checkbox" id="with-recipe" checked={withRecipe} onChange={(e) => setWithRecipe(e.target.checked)} /> Put the recipe in the file</label>
              <p className="note">{withRecipe ? "Open saved can then read the settings back from the picture." : "The file will not say how it was made."} Camera details and location are never included.</p>
              <p id="estimate" role="status">
                {estimate
                  ? `${photo.manifest.sizes.oriented.join(" × ")}. Takes about ${duration(estimate.milliseconds)} and ${megabytes(estimate.memoryBytes)} of memory.${estimate.fileBytes ? ` The file will be ${megabytes(estimate.fileBytes)}.` : ""}`
                  : "Working out how long it takes…"}
              </p>
              <div className="row">
                <button type="button" className="primary" id="save-now" disabled={!settled} onClick={saveFullSize}>Save</button>
                <button type="button" id="save-not" onClick={() => view({})}>Cancel</button>
              </div>
            </section>
          ) : (
            <button type="button" className="primary wide" id="save-full" disabled={!settled || drawing} onClick={() => (setMaking("accurate"), view({ saving: true }))}>Save full size…</button>
          )}
          <div className="row">
            <button type="button" id="save-print" disabled={!settled} onClick={savePrint}>Save small</button>
            <button type="button" id="save-recipe" disabled={!settled} onClick={saveRecipe}>Save recipe</button>
          </div>
          <button type="button" id="save-project" className="wide project" disabled={!settled} onClick={saveProject}>Save project</button>
          <p className="note">A project holds your settings, locked negatives and kept print. Keep it with the photo, which is not inside. Open saved brings it back.</p>
          <p className="note">Grain looks fine in the small preview because each of its pixels covers many grains. Close-ups and accurate full-size prints draw the grains one by one, which can take minutes at full size. Files stay on this computer.</p>
          {offline && <p className="note" id="offline">The darkroom is stored in this browser, so it also opens without internet.</p>}
          <p className="note"><a href="https://github.com/chakri68/film">Source code</a> · <a href="/wasm/licences.txt">Open-source licences</a></p>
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
function Choice<T extends string>(p: { label: string; value: T; options: readonly (readonly [T, string])[]; onChange: (v: T) => void }) {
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
