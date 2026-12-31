import { expect, test, type Page } from "@playwright/test";
import { execFileSync } from "node:child_process";
import { mkdtempSync, readdirSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { freshRecipe, type Recipe } from "../src/recipe";

const root = join(import.meta.dirname, "../..");
const raws = join(root, "fixtures/raw"), profiles = join(root, "profiles");
const campfire = join(raws, "hdrplus-0006_20160721_220618_556-merged.dng"), portrait = join(raws, "hdrplus-0006_20160722_115157_431-frame0.dng");
const run = (...args: string[]) =>
  JSON.parse(execFileSync(join(root, "build-native/core/darkroom"), args, { stdio: ["ignore", "pipe", "ignore"], maxBuffer: 1 << 26 }).toString());
const call = (page: Page, request: object) =>
  page.evaluate(async (r) => {
    const { picture, ...reply } = await (window as any).darkroomCall(r);
    return reply;
  }, request);
const status = (page: Page) => page.locator("#status");
const problem = (page: Page) => page.locator("#problem");
async function open(page: Page, file: string) {
  await page.setInputFiles("#photo", file);
  await expect(page.locator("#photo-info")).toContainText(file.split("/").pop()!, { timeout: 60_000 });
  await expect(status(page)).toHaveText("Print ready.", { timeout: 30_000 });
}
async function slide(page: Page, id: string, steps: number) {
  await page.locator(`#${id}`).focus();
  for (let i = 0; i < Math.abs(steps); i++) await page.keyboard.press(steps > 0 ? "ArrowRight" : "ArrowLeft");
}
async function savedRecipe(page: Page): Promise<Recipe> {
  await expect(status(page)).toHaveText("Print ready.");
  const [download] = await Promise.all([page.waitForEvent("download"), page.click("#save-recipe")]);
  return JSON.parse(readFileSync(await download.path(), "utf8"));
}
const asFile = (name: string, content: string | Buffer) => ({ name, mimeType: "application/octet-stream", buffer: Buffer.from(content) });

let foreign: string[], errors: string[];
test.beforeEach(async ({ page }) => {
  foreign = [];
  errors = [];
  page.on("pageerror", (e) => errors.push(e.message));
  page.on("request", (r) => {
    if (!/^(http:\/\/localhost:4173\/|data:|blob:)/.test(r.url())) foreign.push(r.url());
  });
  await page.goto("/");
  await expect(status(page)).toHaveText("Open a photograph to begin.");
});
test.afterEach(() => {
  expect(foreign).toEqual([]);
  expect(errors).toEqual([]);
});

for (const process of ["normal", "push-one", "pull-one"])
  test(`wedge matches native: ${process}`, async ({ page }) => {
    const { rows } = await call(page, { type: "wedge", process });
    const want = run("wedge", profiles, process);
    let worst = 0;
    rows.forEach((row: any, i: number) => {
      for (const key of ["optimised", "proof", "negativeDensity"])
        row[key].forEach((v: number, c: number) => (worst = Math.max(worst, Math.abs(v - want[i][key][c]))));
    });
    expect(rows.length).toBe(33);
    expect(worst).toBeLessThan(1e-9);
  });

for (const name of readdirSync(raws))
  test(`print matches native: ${name}`, async ({ page }) => {
    await open(page, join(raws, name));
    const dir = mkdtempSync(join(tmpdir(), "darkroom-"));
    const recipe = freshRecipe();
    writeFileSync(join(dir, "r.json"), JSON.stringify(recipe));
    const want = run("print", profiles, join(raws, name), join(dir, "r.json"), "1024", join(dir, "p.ppm"));
    const file = readFileSync(join(dir, "p.ppm"));
    const pixels = file.subarray(file.length - want.width * want.height * 3).toString("base64");
    const got = await page.evaluate(
      async ({ recipe, pixels }) => {
        const r = await (window as any).darkroomCall({ type: "render", recipe, longEdge: 1024, draft: false });
        const want = Uint8Array.from(atob(pixels), (c) => c.charCodeAt(0)), have = r.picture.pixels;
        let worst = 0;
        for (let i = 0, j = 0; i < have.length; i += 4) for (let c = 0; c < 3; c++, j++) worst = Math.max(worst, Math.abs(have[i + c] - want[j]));
        return { worst, width: r.render.width, height: r.render.height, count: want.length };
      },
      { recipe, pixels },
    );
    expect(got.count).toBe(got.width * got.height * 3);
    expect([got.width, got.height]).toEqual([want.width, want.height]);
    expect(got.worst).toBeLessThanOrEqual(1);
  });

test("a saved recipe reproduces the print exactly", async ({ page }) => {
  await open(page, campfire);
  await slide(page, "exposure", -3);
  await slide(page, "print-exposure", 2);
  await slide(page, "magenta", 3);
  const first = await savedRecipe(page);
  expect(first.exposureEV).toBeCloseTo(-1, 9);
  expect(first.print.filterCMY).toEqual([0, 0.075, 0]);
  await page.reload();
  // Recipe first, then a wrong photo, then the right one.
  await page.setInputFiles("#recipe", asFile("my.recipe.json", JSON.stringify(first)));
  await expect(problem(page)).toContainText("Now open the photograph");
  await open(page, portrait);
  await expect(problem(page)).toContainText("not the photograph");
  expect((await savedRecipe(page)).exposureEV).toBe(0);
  await open(page, campfire);
  await expect(problem(page)).toHaveCount(0);
  const again = await savedRecipe(page);
  expect(again).toEqual(first);
});

test("filtration keeps the negative, exposure replaces it", async ({ page }) => {
  await open(page, campfire);
  const a = await savedRecipe(page);
  await slide(page, "yellow", 4);
  const b = await savedRecipe(page);
  await page.getByText("Paper proof").click();
  const c = await savedRecipe(page);
  await slide(page, "exposure", 1);
  const d = await savedRecipe(page);
  expect(b.resolved!.negative).toBe(a.resolved!.negative);
  expect(b.resolved!.print).not.toBe(a.resolved!.print);
  expect(c.resolved!.print).toBe(b.resolved!.print);
  expect(c.resolved!.printPixels).not.toBe(b.resolved!.printPixels);
  expect(d.resolved!.negative).not.toBe(a.resolved!.negative);
});

test("recipes with mistakes leave the print alone", async ({ page }) => {
  await open(page, campfire);
  const good = await savedRecipe(page);
  for (const [text, message] of [
    ["not json", "is not a darkroom recipe"],
    [JSON.stringify({ ...good, schemaVersion: 7 }), "is not a darkroom recipe"],
    [JSON.stringify({ ...good, exposureEV: 40 }), "exposureEV"],
    [JSON.stringify({ ...good, print: { ...good.print, filterCMY: [0, "x", 0] } }), "print.filterCMY"],
  ]) {
    await page.setInputFiles("#recipe", asFile("bad.json", text));
    await expect(problem(page)).toContainText(message);
    expect((await savedRecipe(page)).resolved!.printPixels).toBe(good.resolved!.printPixels);
  }
  const other = { ...good, resolved: { ...good.resolved!, profiles: { ...good.resolved!.profiles, "enlarger.json": "old" } } };
  await page.setInputFiles("#recipe", asFile("old.json", JSON.stringify(other)));
  await expect(problem(page)).toContainText("different profiles (enlarger.json)");
});

test("fast dragging ends on the newest value", async ({ page }) => {
  await open(page, campfire);
  await slide(page, "exposure", 9);
  await slide(page, "exposure", -14);
  const dragged = await savedRecipe(page);
  expect(dragged.exposureEV).toBeCloseTo(-5 / 3, 9);
  const direct = await call(page, { type: "render", recipe: dragged, longEdge: 1024, draft: false });
  expect(direct.render.printPixels).toBe(dragged.resolved!.printPixels);
  expect(direct.render.computed).toEqual([]);
});

test("bad files give an error and keep the current print", async ({ page }) => {
  await open(page, campfire);
  const before = await savedRecipe(page);
  const good = readFileSync(campfire);
  for (const file of [
    asFile("half.dng", good.subarray(0, good.length / 2)),
    asFile("empty.dng", ""),
    asFile("notes.dng", "hello ".repeat(2000)),
    asFile("broken.jpg", Buffer.from([0xff, 0xd8, 0xff, 0xe0, 1, 2, 3, 4, 5, 6, 7, 8, 9])),
  ]) {
    await page.setInputFiles("#photo", file);
    await expect(problem(page)).toContainText(`Could not open ${file.name}.`);
  }
  expect((await savedRecipe(page)).resolved!.printPixels).toBe(before.resolved!.printPixels);
});

test("finished pictures are marked approximate", async ({ page }) => {
  const data = await page.evaluate(() => {
    const c = document.createElement("canvas");
    (c.width = 300), (c.height = 200);
    const g = c.getContext("2d")!;
    (g.fillStyle = "#765"), g.fillRect(0, 0, 300, 200);
    return c.toDataURL("image/jpeg").split(",")[1];
  });
  await page.setInputFiles("#photo", asFile("street.jpg", Buffer.from(data, "base64")));
  await expect(page.locator("#photo-info")).toContainText("not a RAW file");
  await expect(status(page)).toHaveText("Print ready.");
  expect((await savedRecipe(page)).source.balance).toBe("as-shot");
});

test("prints with the network off", async ({ page, context }) => {
  await context.setOffline(true);
  await open(page, campfire);
  const [download] = await Promise.all([page.waitForEvent("download"), page.click("#save-print")]);
  expect(readFileSync(await download.path()).subarray(1, 4).toString()).toBe("PNG");
});

test("timing: edits", async ({ page }, info) => {
  await open(page, campfire);
  const p95 = (v: number[]) => v.sort((a, b) => a - b)[Math.floor(v.length * 0.95)];
  const measure = (kind: string, draft: boolean) =>
    page.evaluate(
      async ({ recipe, kind, draft }) => {
        const times = [];
        for (let i = 0; i < 100; i++) {
          const r = structuredClone(recipe);
          if (kind === "print") r.print.exposureEV = (i % 50) / 25 - 1 + 0.001;
          else r.exposureEV = (i % 50) / 25 - 1 + 0.001;
          const start = performance.now();
          const reply = await (window as any).darkroomCall({ type: "render", recipe: r, longEdge: 1024, draft });
          if (!reply.ok) throw new Error(reply.error);
          times.push(performance.now() - start);
        }
        return times;
      },
      { recipe: freshRecipe(), kind, draft },
    );
  const print = p95(await measure("print", true)), exposure = p95(await measure("exposure", true)), settled = p95(await measure("exposure", false));
  console.log(`[${info.project.name}] p95 of 100: print ${print.toFixed(0)} ms, exposure ${exposure.toFixed(0)} ms, settled ${settled.toFixed(0)} ms`);
  expect(settled).toBeLessThan(500);
});

test("timing: three full frames stay under the memory budget", async ({ page }, info) => {
  await open(page, join(raws, "nasa-iss042e297200.NEF"));
  const sums = [];
  for (let i = 0; i < 3; i++) {
    const r = await call(page, { type: "frame", width: 4080, height: 3072 });
    expect(r.ok, r.error).toBe(true);
    expect(r.heapBytes).toBeLessThan(1.5 * 2 ** 30);
    sums.push(r.frame.checksum);
    console.log(`[${info.project.name}] frame ${i + 1}: ${(r.milliseconds / 1000).toFixed(1)} s, heap ${Math.round(r.heapBytes / 2 ** 20)} MiB with a 16 MP photo open`);
  }
  expect(new Set(sums).size).toBe(1);
});
