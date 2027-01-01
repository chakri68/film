import { expect, test, type Locator, type Page } from "@playwright/test";
import { execFileSync } from "node:child_process";
import { createHash } from "node:crypto";
import { createServer } from "node:http";
import type { AddressInfo } from "node:net";
import { mkdtempSync, readdirSync, readFileSync, writeFileSync } from "node:fs";
import { tmpdir } from "node:os";
import { join } from "node:path";
import { profile } from "../src/files";
import { meter } from "../src/meter";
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
  await page.setInputFiles("#recipe", asFile("older.json", JSON.stringify({ ...good, engineVersion: "0.1.0" })));
  await expect(problem(page)).toContainText("another version of the darkroom");
  expect((await savedRecipe(page)).engineVersion).toBe(good.engineVersion);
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

// A JPEG as phones write it: plain picture, wide colour profile, and a second picture that says how much brighter each place was.
async function phonePicture(page: Page, { orientation = 1, profileFor = "p3", damage = false } = {}) {
  const [plain, gain] = (
    await page.evaluate(() =>
      [[240, 160], [60, 40]].map(([w, h], i) => {
        const c = document.createElement("canvas");
        (c.width = w), (c.height = h);
        const g = c.getContext("2d")!;
        (g.fillStyle = i ? "rgb(102,102,102)" : "rgb(200,60,50)"), g.fillRect(0, 0, w, h);
        if (i) (g.fillStyle = "#fff"), g.fillRect(0, 0, w / 3, h / 3); // the top left corner was brighter
        return c.toDataURL("image/jpeg", 1).split(",")[1];
      }),
    )
  ).map((b) => Buffer.from(b, "base64"));
  const segment = (kind: number, ...body: (string | Uint8Array)[]) => {
    const data = Buffer.concat(body.map((b) => (typeof b === "string" ? Buffer.from(b, "latin1") : b))), head = Buffer.from([0xff, kind, 0, 0]);
    head.writeUInt16BE(data.length + 2, 2);
    return Buffer.concat([head, data]);
  };
  const ascii = (s: string) => new Uint8Array(Buffer.from(s, "latin1"));
  const words = (...v: number[]) => v.reduce((b, x, i) => (b.writeUInt32LE(x, 4 * i), b), Buffer.alloc(4 * v.length));
  const start = (j: Buffer) => 4 + j.readUInt16BE(4); // after JFIF
  const xmp = segment(0xe1, "http://ns.adobe.com/xap/1.0/\0", ascii('<x:xmpmeta><rdf:Description hdrgm:Version="1.0" hdrgm:GainMapMin="0" hdrgm:GainMapMax="2" hdrgm:OffsetSDR="0" hdrgm:OffsetHDR="0"/></x:xmpmeta>'));
  const second = Buffer.concat([gain.subarray(0, 2), xmp, gain.subarray(2)]);
  const exif = segment(0xe1, "Exif\0\0II*\0", words(8), Buffer.from([1, 0, 0x12, 1, 3, 0]), words(1, orientation, 0));
  const p3 = [[0.5151, 0.2412, -0.0011], [0.292, 0.6922, 0.0419], [0.1571, 0.0666, 0.7841]];
  const icc = segment(0xe2, "ICC_PROFILE\0\x01\x01", profileFor === "p3" ? profile("Display P3", p3) : profile());
  const rest = plain.subarray(start(plain)), jfif = plain.subarray(0, start(plain));
  const mpf = (offset: number) => segment(0xe2, "MPF\0II*\0", words(8), Buffer.from([1, 0, 2, 0xb0, 7, 0]), words(32, 26, 0), words(0x30000, 0, 0, 0, 0, second.length, damage ? offset + 300 : offset, 0));
  const before = Buffer.concat([jfif, exif, icc]), length = before.length + mpf(0).length + rest.length;
  return Buffer.concat([before, mpf(length - before.length - 8), rest, second]);
}
test("phone pictures keep their HDR highlights and wide colours", async ({ page }) => {
  const print = async (name: string, options: object) => {
    await page.setInputFiles("#photo", asFile(name, await phonePicture(page, options)));
    await expect(page.locator("#photo-info")).toContainText(name);
    await expect(status(page)).toHaveText("Print ready.");
    return page.getByLabel("Current print").evaluate((c: HTMLCanvasElement) => {
      const mean = (x: number, y: number) => {
        const d = c.getContext("2d")!.getImageData(x * c.width - 8, y * c.height - 8, 16, 16).data;
        return [0, 1, 2].map((k) => d.reduce((sum, v, i) => sum + (i % 4 === k ? v / 256 : 0), 0));
      };
      return { shape: c.width > c.height, topLeft: mean(0.15, 0.15), topRight: mean(0.85, 0.15), bottomLeft: mean(0.15, 0.85), bottomRight: mean(0.85, 0.85) };
    });
  };
  const upright = await print("upright.jpg", {});
  await expect(page.locator("#photo-info")).toContainText("up to 1.2 stops brighter");
  expect(upright.shape).toBe(true);
  expect(upright.topLeft[1]).toBeGreaterThan(upright.topRight[1] + 20);
  expect(Math.abs(upright.topRight[1] - upright.bottomRight[1])).toBeLessThan(4);
  // Held on its side: a quarter turn clockwise takes the bright corner to the top right.
  const turned = await print("turned.jpg", { orientation: 6 });
  expect(turned.shape).toBe(false);
  expect(turned.topRight[1]).toBeGreaterThan(turned.topLeft[1] + 20);
  expect(turned.topRight[1]).toBeGreaterThan(turned.bottomRight[1] + 20);
  // The same numbers in a narrower profile are a duller red.
  const narrow = await print("narrow.jpg", { profileFor: "srgb" });
  expect(upright.bottomRight[0] - upright.bottomRight[1]).toBeGreaterThan(narrow.bottomRight[0] - narrow.bottomRight[1] + 4);
  // A broken second picture costs only the extra highlights.
  const broken = await print("broken.jpg", { damage: true });
  await expect(page.locator("#photo-info")).not.toContainText("HDR");
  expect(Math.abs(broken.topLeft[1] - broken.topRight[1])).toBeLessThan(4);
});

test("vivid colour and camera noise are choices that undo and travel in the recipe", async ({ page }) => {
  await open(page, join(raws, "hdrplus-33TJ_20150731_214303_007-merged.dng"));
  const look = () => page.getByLabel("Current print").evaluate((c: HTMLCanvasElement) => c.toDataURL());
  const settled = async () => (await expect(status(page)).toHaveText("Print ready."), look());
  const first = await settled();
  const fresh = await savedRecipe(page);
  expect([fresh.stock, fresh.reconstruction.noise]).toEqual(["night-500t@1", "estimated"]);
  await page.getByRole("radiogroup", { name: "Colour" }).or(page.getByRole("group", { name: "Colour" })).getByText("Vivid").click();
  await expect.poll(look).not.toBe(first);
  const vivid = await settled();
  await page.getByRole("radiogroup", { name: "Camera noise" }).or(page.getByRole("group", { name: "Camera noise" })).getByText("As recorded").click();
  await expect.poll(look).not.toBe(vivid);
  const both = await savedRecipe(page);
  expect([both.stock, both.reconstruction.noise]).toEqual(["night-500t-vivid@1", "measured"]);
  await page.getByRole("button", { name: "Undo" }).click();
  await expect.poll(look).toBe(vivid);
  await page.getByRole("button", { name: "Undo" }).click();
  await expect.poll(look).toBe(first);
  // A finished picture says nothing about its sensor, so there is nothing to choose.
  await page.setInputFiles("#photo", asFile("phone.jpg", await phonePicture(page)));
  await expect(page.locator("#photo-info")).toContainText("phone.jpg");
  await expect(page.getByText("Camera noise")).toHaveCount(0);
});

test("the light table shows the negative and leaves the print alone", async ({ page }) => {
  await open(page, campfire);
  const pixels = (name: string) => page.getByRole("img", { name }).evaluate((c: HTMLCanvasElement) => `${c.width} ${c.toDataURL()}`);
  const before = await savedRecipe(page);
  await page.click("#table");
  await expect(page.locator("#table-status")).toContainText("The negative on a light table");
  await expect(page.getByLabel("Current print")).toBeHidden();
  // The same picture as the native engine makes, in its small or its sharp size.
  const dir = mkdtempSync(join(tmpdir(), "darkroom-"));
  writeFileSync(join(dir, "r.json"), JSON.stringify(before));
  await page.waitForTimeout(1000);
  const width = await page.getByRole("img", { name: "Negative" }).evaluate((c: HTMLCanvasElement) => c.width);
  const want = run("negative", profiles, campfire, join(dir, "r.json"), String(width), join(dir, "n.ppm"));
  const file = readFileSync(join(dir, "n.ppm"));
  const wrong = await page.getByRole("img", { name: "Negative" }).evaluate((c: HTMLCanvasElement, base64) => {
    const want = Uint8Array.from(atob(base64), (x) => x.charCodeAt(0)), got = c.getContext("2d")!.getImageData(0, 0, c.width, c.height).data;
    let wrong = Number(want.length !== (got.length / 4) * 3);
    for (let i = 0; i < got.length / 4; i++) for (let k = 0; k < 3; k++) wrong += Number(Math.abs(got[4 * i + k] - want[3 * i + k]) > 1);
    return wrong;
  }, file.subarray(file.length - want.width * want.height * 3).toString("base64"));
  expect(wrong).toBe(0);
  // Print settings do nothing to it, film settings do.
  const negative = await pixels("Negative");
  await slide(page, "print-exposure", 3);
  await expect(status(page)).toHaveText("Print ready.");
  await page.waitForTimeout(500);
  expect(await pixels("Negative")).toBe(negative);
  await slide(page, "exposure", 3);
  await expect.poll(() => pixels("Negative")).not.toBe(negative);
  await page.click("#undo");
  await page.click("#undo");
  await expect.poll(() => pixels("Negative")).toBe(negative);
  await page.keyboard.press("Escape");
  await expect(page.getByLabel("Current print")).toBeVisible();
  await expect(page.getByRole("img", { name: "Negative" })).toHaveCount(0);
  expect((await savedRecipe(page)).resolved).toEqual(before.resolved);
});

test("a close-up of the negative matches native and is the same spot as in the print", async ({ page }, info) => {
  await open(page, campfire);
  const recipe = await savedRecipe(page);
  await page.click("#table");
  await page.getByRole("img", { name: "Negative on a light table" }).click();
  const grain = page.getByRole("img", { name: "Close-up of the negative" }), note = page.locator("#table-status");
  await expect(note).toHaveText("The negative. Actual pixels, with grain.", { timeout: 60_000 });
  const first = await pixelsOf(page, "Close-up of the negative");
  await slide(page, "print-exposure", 2); // the print is another, the film is not
  await savedRecipe(page);
  await expect(note).toHaveText("The negative. Actual pixels, with grain.", { timeout: 1500 });
  expect(await pixelsOf(page, "Close-up of the negative")).toBe(first);

  // A small part against the native engine.
  const file = info.outputPath("recipe.json"), out = info.outputPath("negative.ppm");
  writeFileSync(file, JSON.stringify(recipe));
  run("reference", profiles, campfire, file, "16", out, "2000", "1500", "96", "96", "negative");
  const native = readFileSync(out).subarray(-96 * 96 * 3);
  const mine = await page.evaluate(async (r) => Array.from((await (window as any).darkroomCall({ type: "closeUp", recipe: r, region: [2000, 1500, 96, 96], negative: true })).picture.pixels as Uint8ClampedArray), recipe);
  let worst = 0;
  for (let i = 0; i < 96 * 96; i++) for (let c = 0; c < 3; c++) worst = Math.max(worst, Math.abs(mine[4 * i + c] - native[3 * i + c]));
  expect(worst).toBeLessThanOrEqual(1);

  await page.click("#table"); // the print at the same spot, and back
  await expect(share(page)).toHaveText("Actual pixels, with grain.", { timeout: 60_000 });
  await page.click("#table");
  await expect(note).toHaveText("The negative. Actual pixels, with grain.", { timeout: 60_000 });
  expect(await pixelsOf(page, "Close-up of the negative")).toBe(first);
  await page.keyboard.press("Escape");
  await expect(grain).toHaveCount(0);
  await expect(page.getByRole("img", { name: "Negative on a light table" })).toBeVisible();
  await page.keyboard.press("Escape");
  await expect(page.getByRole("img", { name: "Current print" })).toBeVisible();
});

test("a meter reading puts the spot at mid grey, or says why it cannot", () => {
  const read = (light: [number, number, number], ev = 0, clipped = 0) => meter({ light, clipped }, ev);
  expect(read([-2, -2, -2]).ev).toBeCloseTo(2, 9);
  expect(read([1.1, 1.1, 1.1], 1).ev).toBeCloseTo(0, 9);
  expect(read([0, 0, 0], 4 / 3).ev).toBeCloseTo(4 / 3, 9);
  expect(read([-0.1, -0.1, -0.1]).note).not.toMatch(/its colour|limit/);
  expect(read([-9, -9, -9])).toMatchObject({ ev: 5, note: expect.stringContaining("limit of +5") });
  expect(read([7, 7, 7]).ev).toBe(-5);
  expect(read([-1, 0, 1.2]).note).toContain("bluish");
  expect(read([0.2, 0.2, -1.4]).note).toContain("yellowish");
  expect(read([1, 1, 1], 0, 0.5)).toEqual({ note: expect.stringContaining("too bright") });
});

test("metering sets the film exposure in one step, by mouse or keyboard", async ({ page }) => {
  await open(page, portrait);
  const light = async (at: [number, number]) => (await call(page, { type: "inspect", recipe: await savedRecipe(page), longEdge: 1024, at })).spot.light[1];
  const print = page.getByLabel("Current print");
  for (const keyboard of [false, true]) {
    const before = await savedRecipe(page);
    await page.click("#meter");
    await expect(page.locator("#meter-help")).toBeVisible();
    let at: [number, number] = [0.1, 0.3]; // the sky
    if (keyboard) {
      at = [0.5, 0.5];
      await expect(print).toBeFocused();
      await page.keyboard.press("Enter");
    } else {
      const box = (await print.boundingBox())!;
      await print.click({ position: { x: box.width * at[0], y: box.height * at[1] } });
    }
    await expect(page.locator("#meter-note")).toContainText("Metered");
    await expect(page.locator("#meter-help")).toHaveCount(0);
    expect((await savedRecipe(page)).exposureEV).not.toBe(before.exposureEV);
    expect(Math.abs(await light(at))).toBeLessThan(0.25); // a sixth from the steps of the slider, and the mouse lands on whole pixels
    await page.click("#undo");
    expect((await savedRecipe(page)).exposureEV).toBe(before.exposureEV);
    await expect(page.locator("#meter-note")).toBeEmpty();
  }
  await page.click("#meter");
  await page.keyboard.press("Escape");
  await expect(page.locator("#meter-help")).toHaveCount(0);
  await expect(page.locator("#undo")).toBeDisabled();
});

test("five exposures are real prints, centred on the current one, and one click picks", async ({ page }) => {
  await open(page, campfire);
  const sheet = page.locator(".brackets button"), labels = () => sheet.evaluateAll((all) => all.map((b) => b.getAttribute("aria-label")));
  const ready = () => expect(page.locator("#brackets-status")).toContainText("Click the one");
  await page.click("#brackets");
  await ready();
  expect(await labels()).toEqual(["−2", "−1", "0", "+1", "+2"].map((v) => `Film exposure ${v} EV`));
  await expect(sheet.nth(2)).toContainText("now");
  // Everything fits beside the sidebar, whatever the window.
  for (const [width, height] of [[1280, 720], [1000, 900], [1792, 980]]) {
    await page.setViewportSize({ width, height });
    await expect.poll(async () => {
      const boxes = await Promise.all([0, 4].map((i) => sheet.nth(i).boundingBox())), caption = (await page.locator("#brackets-status").boundingBox())!;
      return boxes[0]!.y >= 0 && boxes[0]!.width > 200 && boxes[1]!.x + boxes[1]!.width <= width - 320 && caption.y + caption.height <= height;
    }).toBe(true);
  }
  const wrong = await sheet.locator("canvas").evaluateAll(async (all, recipe) => {
    let wrong = 0;
    for (const [i, c] of (all as HTMLCanvasElement[]).entries()) {
      const { picture } = await (window as any).darkroomCall({ type: "render", recipe: { ...recipe, exposureEV: i - 2 }, longEdge: 1024, draft: false });
      const got = c.getContext("2d")!.getImageData(0, 0, c.width, c.height).data;
      wrong += Number(got.length !== picture.pixels.length);
      for (let k = 0; k < got.length; k++) wrong += Number(got[k] !== picture.pixels[k]);
    }
    return wrong;
  }, await savedRecipe(page));
  expect(wrong).toBe(0);
  // Print settings reach all five.
  const first = () => sheet.first().locator("canvas").evaluate((c: HTMLCanvasElement) => c.toDataURL());
  const before = await first();
  await slide(page, "print-exposure", 3);
  await expect.poll(first).not.toBe(before);
  await sheet.nth(3).click();
  await expect(sheet).toHaveCount(0);
  await expect(page.getByLabel("Current print")).toBeVisible();
  expect((await savedRecipe(page)).exposureEV).toBe(1);
  await page.click("#undo");
  expect((await savedRecipe(page)).exposureEV).toBe(0);
  // Near the end of the slider the sheet moves inwards.
  await slide(page, "exposure", 14);
  await expect(status(page)).toHaveText("Print ready.");
  await page.click("#brackets");
  await ready();
  expect((await labels())[4]).toBe("Film exposure +5 EV");
  await page.keyboard.press("Escape");
  await expect(sheet).toHaveCount(0);
});

test("prints with the network off", async ({ page, context }) => {
  await context.setOffline(true);
  await open(page, campfire);
  const [download] = await Promise.all([page.waitForEvent("download"), page.click("#save-print")]);
  expect(readFileSync(await download.path()).subarray(1, 4).toString()).toBe("PNG");
});

const share = (page: Page) => page.locator("#close-up-status");
const closeUpPixels = (page: Page) =>
  page.getByRole("img", { name: "Close-up with grain" }).evaluate((c: HTMLCanvasElement) => {
    const { data } = c.getContext("2d")!.getImageData(0, 0, c.width, c.height);
    let hash = 0;
    for (const v of data) hash = (Math.imul(hash, 31) + v) | 0;
    return `${c.width}x${c.height}:${hash}`;
  });

test("once visited, it opens and works without internet", async ({ page, context }) => {
  await expect(page.locator("#offline")).toBeVisible({ timeout: 20_000 });
  await context.setOffline(true);
  await page.reload();
  await expect(status(page)).toHaveText("Open a photograph to begin.");
  await open(page, campfire);
  await page.click("#close-up"); // needs the grain helpers, which were not loaded before
  await expect(share(page)).toHaveText("Actual pixels, with grain.", { timeout: 60_000 });
  const [download] = await Promise.all([page.waitForEvent("download"), page.click("#save-print")]);
  expect(readFileSync(await download.path()).subarray(1, 4).toString()).toBe("PNG");
});

test("a new version takes over when the page opens, and never during work", async ({ browser }) => {
  // The built app from a server of its own, which can publish another version.
  const dist = join(root, "web/dist"), sha = (b: Buffer | string) => createHash("sha256").update(b).digest("hex");
  const plain = readFileSync(join(dist, "index.html"), "utf8"), worker = readFileSync(join(dist, "sw.js"), "utf8");
  let version = 1, honest = true;
  const types: Record<string, string> = { js: "text/javascript", mjs: "text/javascript", css: "text/css", wasm: "application/wasm", json: "application/json", html: "text/html", txt: "text/plain" };
  const html = (v: number) => plain.replace("<title>Darkroom", `<title>Darkroom v${v}`);
  const server = createServer((request, response) => {
    const path = new URL(request.url!, "http://x").pathname, file = path === "/" ? "/index.html" : path;
    response.setHeader("content-type", types[file.split(".").pop()!] ?? "application/octet-stream");
    if (file === "/index.html") return response.end(html(honest ? version : version - 1)); // as a slow server would, the old page
    if (file === "/sw.js") return response.end(worker.replace(sha(plain), sha(html(version))).replace(/VERSION = "/, `VERSION = "v${version}-`));
    response.end(readFileSync(join(dist, file)));
  });
  await new Promise<void>((resolve) => server.listen(0, "localhost", resolve));
  const context = await browser.newContext();
  try {
    const page = await context.newPage(), address = `http://localhost:${(server.address() as AddressInfo).port}/`;
    await page.goto(address);
    await expect(page.locator("#offline")).toBeVisible({ timeout: 20_000 });
    await expect(page).toHaveTitle("Darkroom v1");
    version = 2;
    await page.reload();
    await expect(page).toHaveTitle("Darkroom v2", { timeout: 20_000 });
    await expect(status(page)).toHaveText("Open a photograph to begin.");
    // With a photo open, it stays.
    await open(page, campfire);
    version = 3;
    const installed = page.evaluate(async () => {
      const r = (await navigator.serviceWorker.getRegistration())!;
      await r.update();
      while (!r.waiting) await new Promise((done) => setTimeout(done, 50));
    });
    await installed;
    await slide(page, "exposure", 2);
    await savedRecipe(page);
    await expect(page).toHaveTitle("Darkroom v2");
    await page.reload(); // the next visit
    await expect(page).toHaveTitle("Darkroom v3", { timeout: 20_000 });
    // Files that do not belong together are refused, and the working version stays.
    (version = 4), (honest = false);
    await page.reload();
    await page.waitForTimeout(1500);
    await expect(page).toHaveTitle("Darkroom v3");
    await expect(status(page)).toHaveText("Open a photograph to begin.");
    honest = true;
    await page.reload();
    await expect(page).toHaveTitle("Darkroom v4", { timeout: 20_000 });
  } finally {
    await context.close();
    server.close();
  }
});

test("close-up matches native", async ({ page }) => {
  await open(page, campfire);
  const dir = mkdtempSync(join(tmpdir(), "darkroom-")), region = [1700, 1500, 128, 128] as const;
  const recipe: Recipe = { ...freshRecipe(), process: "push-one" };
  writeFileSync(join(dir, "r.json"), JSON.stringify(recipe));
  run("reference", profiles, campfire, join(dir, "r.json"), "16", join(dir, "p.ppm"), ...region.map(String));
  const file = readFileSync(join(dir, "p.ppm"));
  const pixels = file.subarray(file.length - 128 * 128 * 3).toString("base64");
  const off = await page.evaluate(
    async ({ recipe, region, pixels }) => {
      const r = await (window as any).darkroomCall({ type: "closeUp", recipe, region });
      const want = Uint8Array.from(atob(pixels), (c) => c.charCodeAt(0)), have = r.picture.pixels;
      let over = 0;
      for (let i = 0, j = 0; i < have.length; i += 4) for (let c = 0; c < 3; c++, j++) over += Number(Math.abs(have[i + c] - want[j]) > 1);
      return over / want.length;
    },
    { recipe, region, pixels },
  );
  expect(off).toBeLessThan(0.0001);
});

test("close-up follows the settings and repeats exactly", async ({ page }) => {
  await open(page, campfire);
  await page.getByRole("img", { name: "Current print" }).click({ position: { x: 3, y: 3 } }); // a corner stays inside the frame
  await expect(share(page)).toHaveText("Actual pixels, with grain.", { timeout: 60_000 });
  const normal = await closeUpPixels(page);
  expect(normal).toMatch(/^512x512:/);
  await page.getByText("Push 1").click();
  await expect(share(page)).toContainText("Developing grain");
  await page.getByText("Normal", { exact: true }).click(); // overtakes the pushed one
  await expect(share(page)).toHaveText("Actual pixels, with grain.", { timeout: 60_000 });
  expect(await closeUpPixels(page)).toBe(normal);
  await page.keyboard.press("Escape");
  await expect(page.getByRole("img", { name: "Current print" })).toBeVisible();
});

test("a quick full-size print matches native, says what it is, and is never the default", async ({ page }) => {
  await open(page, campfire);
  const recipe = freshRecipe(), dir = mkdtempSync(join(tmpdir(), "darkroom-")), region = [1900, 1300, 128, 128];
  writeFileSync(join(dir, "r.json"), JSON.stringify(recipe));
  run("reference", profiles, campfire, join(dir, "r.json"), "16", join(dir, "p.ppm"), ...region.map(String), "fast");
  const file = readFileSync(join(dir, "p.ppm")), pixels = file.subarray(file.length - 128 * 128 * 3).toString("base64");
  const seen = await page.evaluate(
    async ({ recipe, region, pixels }) => {
      const r = await (window as any).darkroomCall({ type: "fullSize", recipe, format: "png", quick: true, note: "test" });
      const print = await createImageBitmap(r.file, region[0], region[1], region[2], region[3]), g = new OffscreenCanvas(128, 128).getContext("2d")!;
      g.drawImage(print, 0, 0);
      const have = g.getImageData(0, 0, 128, 128).data, want = Uint8Array.from(atob(pixels), (c) => c.charCodeAt(0));
      let over = 0;
      for (let i = 0, j = 0; i < have.length; i += 4) for (let c = 0; c < 3; c++, j++) over += Number(Math.abs(have[i + c] - want[j]) > 1);
      return over / want.length;
    },
    { recipe, region, pixels },
  );
  expect(seen).toBeLessThan(0.0001);
  const before = await savedRecipe(page);
  await page.click("#save-full");
  await expect(page.locator("#making-note")).toContainText("Draws every grain");
  await page.locator("#saving").getByText("Quick", { exact: true }).click();
  await expect(page.locator("#making-note")).toContainText("Approximate");
  await expect(page.locator("#estimate")).toContainText("Takes about", { timeout: 60_000 });
  const [download] = await Promise.all([page.waitForEvent("download", { timeout: 60_000 }), page.click("#save-now")]);
  expect(download.suggestedFilename()).toMatch(/-print-full-quick\.jpg$/);
  const saved = readFileSync(await download.path());
  expect(saved.includes("Quick print with approximate grain.")).toBe(true);
  await page.click("#save-full"); // back to accurate every time
  await expect(page.locator("#making-note")).toContainText("Draws every grain");
  await page.click("#save-not");
  await slide(page, "exposure", 3);
  await page.setInputFiles("#recipe", asFile("quick.jpg", saved));
  await expect(page.locator('output[for="exposure"]')).toHaveText("0 EV");
  expect((await savedRecipe(page)).resolved).toEqual(before.resolved);
});

test("a full-size print can be cancelled quickly and leaves everything usable", async ({ page }) => {
  await open(page, campfire);
  const before = await savedRecipe(page);
  await page.click("#save-full");
  await page.click("#save-now"); // without waiting for the estimate
  await expect(page.locator("#export-status")).toContainText("1%", { timeout: 60_000 });
  await expect(page.locator("#exposure")).toBeDisabled();
  const start = Date.now();
  await page.click("#cancel");
  await expect(page.locator("#save-now")).toBeEnabled();
  expect(Date.now() - start).toBeLessThan(1000);
  await expect(problem(page)).toHaveCount(0);
  expect((await savedRecipe(page)).resolved!.printPixels).toBe(before.resolved!.printPixels);
});

test("a small picture prints at full size, and old recipes still open", async ({ page }, info) => {
  test.setTimeout(240_000);
  const data = await page.evaluate(() => {
    const c = document.createElement("canvas");
    (c.width = 300), (c.height = 200);
    const g = c.getContext("2d")!;
    (g.fillStyle = "#000"), g.fillRect(0, 0, 300, 200);
    return c.toDataURL("image/png").split(",")[1];
  });
  await page.setInputFiles("#photo", asFile("wall.png", Buffer.from(data, "base64")));
  await expect(status(page)).toHaveText("Print ready.");
  // Black, because every size of print holds the whole film area and all its grains.
  const { seed, ...old } = await savedRecipe(page);
  await page.setInputFiles("#recipe", asFile("old.json", JSON.stringify(old)));
  await expect(status(page)).toHaveText("Print ready.");
  expect((await savedRecipe(page)).seed).toBe(seed);
  await page.click("#close-up");
  await expect(share(page)).toHaveText("Enlarged 13.3 times, with grain.", { timeout: 60_000 });
  expect(await closeUpPixels(page)).toMatch(/^512x512:/);
  await page.keyboard.press("Escape");
  const files: Record<string, Buffer> = {}, settings = await savedRecipe(page);
  for (const [name, end] of [["PNG", "png"], ["TIFF", "tif"], ["JPEG", "jpg"]]) {
    await page.click("#save-full");
    await page.locator("#saving").getByText(name, { exact: true }).click();
    expect(await page.evaluate(() => document.scrollingElement!.scrollTop)).toBe(0); // only the sidebar scrolls
    await expect(page.locator("#estimate")).toContainText("300 × 200. Takes about", { timeout: 60_000 });
    const [download] = await Promise.all([page.waitForEvent("download", { timeout: 60_000 }), page.click("#save-now")]);
    expect(download.suggestedFilename()).toBe(`wall-print-full.${end}`);
    await download.saveAs(info.outputPath(`print.${end}`));
    files[end] = readFileSync(info.outputPath(`print.${end}`));
    await expect(page.locator("#saving")).toHaveCount(0);
  }
  // An independent reader gets the same picture, size, profile and recipe from each.
  const seen = JSON.parse(execFileSync("python3", [join(import.meta.dirname, "read_prints.py"), ...["png", "tif", "jpg"].map((e) => info.outputPath(`print.${e}`))]).toString());
  expect(seen.size).toEqual([[300, 200], [300, 200], [300, 200]]);
  expect(seen.tiffBits).toEqual([16, 16, 16]);
  expect(seen.tiffAgainstPng).toBeLessThan(1.003); // of 255; the PNG is those values rounded up or down by the dither
  expect(seen.tiffFiner).toBe(true);
  expect(seen.jpegAgainstPng).toBeLessThan(3);
  expect(seen.profileError).toBeLessThan(1.01); // of 255, converting to the reader's own sRGB
  expect(seen.private).toEqual([]);
  // Settings come back from a picture, and a file without them says so.
  for (const end of ["png", "tif", "jpg"]) {
    await slide(page, "exposure", 3);
    await page.setInputFiles("#recipe", asFile(`print.${end}`, files[end]));
    await expect(page.locator('output[for="exposure"]')).toHaveText("0 EV");
    expect((await savedRecipe(page)).resolved).toEqual(settings.resolved);
  }
  await page.click("#save-full");
  await page.uncheck("#with-recipe");
  const [bare] = await Promise.all([page.waitForEvent("download", { timeout: 60_000 }), page.click("#save-now")]);
  const plain = readFileSync(await bare.path());
  expect(plain.includes("darkroom-recipe")).toBe(false);
  expect(plain.includes("shown as screen")).toBe(true);
  await page.setInputFiles("#recipe", asFile("plain.jpg", plain));
  await expect(problem(page)).toHaveText("plain.jpg has no darkroom recipe in it.");
});

const pixelsOf = (page: Page, name: string) =>
  page.getByRole("img", { name, exact: true }).evaluate((c: HTMLCanvasElement) => Array.from(c.getContext("2d")!.getImageData(0, 0, c.width, c.height).data).reduce((h, v) => (Math.imul(h, 31) + v) | 0, 0));

test("undo and redo step through whole changes", async ({ page }) => {
  await open(page, campfire);
  await expect(page.locator("#undo")).toBeDisabled();
  const start = await savedRecipe(page);
  await slide(page, "exposure", -4); // one quick run of key presses
  await page.getByText("Push 1").click();
  await slide(page, "magenta", 2);
  const end = await savedRecipe(page);
  await page.keyboard.press("Control+z");
  expect((await savedRecipe(page)).print.filterCMY).toEqual([0, 0, 0]);
  await page.click("#undo");
  expect((await savedRecipe(page)).process).toBe("normal");
  await page.click("#undo");
  expect(await savedRecipe(page)).toEqual(start);
  await expect(page.locator("#undo")).toBeDisabled();
  await page.keyboard.press("Control+Shift+z");
  await page.keyboard.press("Control+y");
  await page.click("#redo");
  expect(await savedRecipe(page)).toEqual(end);
  await expect(page.locator("#redo")).toBeDisabled();
  await page.click("#undo");
  await slide(page, "yellow", 1); // a new change drops what was undone
  await expect(page.locator("#redo")).toBeDisabled();
  await open(page, portrait);
  await expect(page.locator("#undo")).toBeDisabled();
});

test("one drag is one step, however long it pauses", async ({ page }) => {
  await open(page, campfire);
  const box = (await page.locator("#exposure").boundingBox())!, y = box.y + box.height / 2;
  await page.mouse.move(box.x + box.width / 2, y);
  await page.mouse.down();
  await page.mouse.move(box.x + box.width * 0.6, y, { steps: 4 });
  await page.waitForTimeout(1000);
  await page.mouse.move(box.x + box.width * 0.3, y, { steps: 4 });
  await page.mouse.up();
  expect((await savedRecipe(page)).exposureEV).toBeLessThan(-1);
  await page.click("#undo");
  expect((await savedRecipe(page)).exposureEV).toBe(0);
  await expect(page.locator("#undo")).toBeDisabled();
});

test("the daylight film suits daylight, prints as native, and travels in the recipe", async ({ page }, info) => {
  await open(page, campfire);
  const hint = page.locator("#film-hint"), night = await pixelsOf(page, "Current print");
  await expect(hint).toHaveCount(0);
  await page.getByText("Day 160D", { exact: true }).click();
  await expect(hint).toContainText("The camera saw lamplight here.");
  const day = await savedRecipe(page);
  expect([day.stock, day.source.balance, day.print.calibration]).toEqual(["day-160d@1", "daylight", "print-calibration-day-160d@1"]);
  expect(await pixelsOf(page, "Current print")).not.toBe(night);
  await page.locator(".choice").getByText("Vivid").click();
  await page.getByText("Match camera").click();
  await expect(hint).toHaveCount(0);
  const both = await savedRecipe(page);
  expect([both.stock, both.source.balance]).toEqual(["day-160d-vivid@1", "as-shot"]);
  for (let i = 0; i < 3; i++) await page.click("#undo");
  await savedRecipe(page);
  await expect.poll(() => pixelsOf(page, "Current print")).toBe(night);

  await page.setInputFiles("#recipe", asFile("day.json", JSON.stringify(day)));
  await expect(page.getByRole("radio", { name: "Day 160D" })).toBeChecked();
  expect((await savedRecipe(page)).resolved!.printPixels).toBe(day.resolved!.printPixels);
  await expect(problem(page)).toHaveCount(0);
  const mixed = { ...day, source: { ...day.source, balance: "tungsten" } };
  await page.setInputFiles("#recipe", asFile("mixed.json", JSON.stringify(mixed)));
  await expect(problem(page)).toContainText("source.balance");

  // Grain is drawn by helpers, which load the film themselves.
  const file = info.outputPath("recipe.json"), out = info.outputPath("day.ppm");
  writeFileSync(file, JSON.stringify(day));
  run("reference", profiles, campfire, file, "16", out, "2000", "1500", "96", "96");
  const native = readFileSync(out).subarray(-96 * 96 * 3);
  const mine = await page.evaluate(async (r) => Array.from((await (window as any).darkroomCall({ type: "closeUp", recipe: r, region: [2000, 1500, 96, 96] })).picture.pixels as Uint8ClampedArray), day);
  let worst = 0;
  for (let i = 0; i < 96 * 96; i++) for (let c = 0; c < 3; c++) worst = Math.max(worst, Math.abs(mine[4 * i + c] - native[3 * i + c]));
  expect(worst).toBeLessThanOrEqual(1);
  await open(page, portrait); // taken by day; a new photo starts on the night film
  await expect(hint).toContainText("The camera saw daylight here. Day 160D is made for it.");
});

test("missing detail is marked over the print, and what the camera lost stays lost", async ({ page }, info) => {
  await open(page, campfire);
  const plain = await pixelsOf(page, "Current print");
  const marks = async (recipe: Recipe) => (await call(page, { type: "marks", recipe, longEdge: 1024 })).marks.shares;
  const layer = page.locator("canvas.marks"), legend = page.locator("#marks-legend");
  await page.getByLabel("Mark missing detail").check();
  await expect(layer).toBeVisible();
  await expect(legend).toContainText("too bright for the camera");
  const start = await savedRecipe(page), before = await marks(start);
  const file = info.outputPath("recipe.json");
  writeFileSync(file, JSON.stringify(start));
  const native = run("marks", profiles, campfire, file, "1024").shares;
  for (const kind of ["camera", "white", "black"]) expect(Math.abs(native[kind] - before[kind])).toBeLessThan(1e-4);

  await slide(page, "exposure", 9); // three stops more light on the film
  const bright = await marks(await savedRecipe(page));
  expect(bright.camera).toBe(before.camera);
  expect(bright.white).toBeGreaterThan(10 * before.white); // about 1%, as the film holds light well
  await expect(legend).toContainText("pure white in this print");
  // The layer shows exactly those pixels, above the whole print.
  const blue = () => layer.evaluate((c: HTMLCanvasElement) => {
    const { data } = c.getContext("2d")!.getImageData(0, 0, c.width, c.height);
    let n = 0;
    for (let i = 0; i < data.length; i += 4) n += Number(data[i] === 57 && data[i + 1] === 135 && data[i + 3] === 255);
    return n / (data.length / 4);
  });
  await expect.poll(blue).toBeCloseTo(bright.white, 6);
  const print = (await page.getByRole("img", { name: "Current print" }).boundingBox())!, over = (await layer.boundingBox())!;
  for (const side of ["x", "y", "width", "height"] as const) expect(Math.abs(print[side] - over[side])).toBeLessThan(1);
  await slide(page, "print-exposure", 9); // printing darker brings some of it back
  const darker = await marks(await savedRecipe(page));
  expect(darker.camera).toBe(before.camera);
  expect(darker.white).toBeLessThan(bright.white / 2);

  await page.click("#undo");
  await page.click("#undo");
  await savedRecipe(page);
  await expect.poll(() => pixelsOf(page, "Current print")).toBe(plain); // drawn over the print, not into it
  await page.getByRole("img", { name: "Current print" }).click(); // and a click goes through to the print
  await expect(page.getByLabel("Close-up with grain")).toBeVisible();
  await page.keyboard.press("Escape");
  await page.getByLabel("Mark missing detail").uncheck();
  await expect(layer).toHaveCount(0);
  await expect(legend).toHaveCount(0);
});

test("a locked negative stays as it was while others are tried", async ({ page }) => {
  await open(page, campfire);
  const locked = page.getByRole("list", { name: "Locked negatives" }).getByRole("button");
  await slide(page, "print-exposure", 2);
  await savedRecipe(page); // settled
  await page.click("#lock");
  await expect(locked).toHaveText(["Negative 1 0 EV, normal"]);
  await slide(page, "yellow", 2); // printing goes on, from the same negative
  const first = await savedRecipe(page);
  await expect(page.locator("#lock-note")).toContainText("Printing from negative 1.");

  await page.locator(".choice").getByText("Push 1").click();
  await slide(page, "exposure", -3);
  await slide(page, "print-exposure", -5);
  const second = await savedRecipe(page);
  expect(second.resolved!.negative).not.toBe(first.resolved!.negative);
  await expect(page.locator("#lock-note")).toContainText("a new negative, not locked yet");
  await page.click("#lock");
  await expect(locked).toHaveText(["Negative 1 0 EV, normal", "Negative 2 −1 EV, pushed 1 stop"]);
  await expect(locked.nth(1)).toHaveAttribute("aria-current", "true");

  await locked.nth(0).click(); // the same negative and the print last made from it, to the last pixel
  expect(await savedRecipe(page)).toEqual(first);
  await page.click("#undo"); // going back is one step
  expect(await savedRecipe(page)).toEqual(second);

  // Film settings that only pass over a locked negative leave its print alone.
  await page.locator(".choice").getByText("Pull 1").click();
  await slide(page, "print-exposure", 9);
  await page.locator(".choice").getByText("Push 1").click();
  expect((await savedRecipe(page)).resolved!.negative).toBe(second.resolved!.negative);
  await locked.nth(1).click();
  expect(await savedRecipe(page)).toEqual(second);

  // The way of showing it belongs to the screen, and anything else that differs is named.
  await page.locator(".choice").getByText("Paper proof").click();
  await page.locator(".choice").getByText("Vivid").click();
  await savedRecipe(page);
  await page.click("#lock");
  await expect(locked.nth(2)).toContainText("colour: vivid");
  await locked.nth(0).click();
  const proof = await savedRecipe(page);
  expect([proof.render.display, proof.stock, proof.resolved!.print]).toEqual(["print-proof", first.stock, first.resolved!.print]);

  await page.click("#unlock");
  await expect(locked).toHaveCount(2);
  expect(await savedRecipe(page)).toEqual(proof); // only the list changes
  page.once("dialog", (d) => d.dismiss()); // unsaved work is not dropped without asking
  await page.setInputFiles("#photo", portrait);
  await expect(locked).toHaveCount(2);
  page.once("dialog", (d) => d.accept());
  await open(page, portrait);
  await expect(locked).toHaveCount(0);
});

test("a project brings back all the work in a fresh browser", async ({ page, browser }) => {
  await open(page, campfire);
  const locked = (p: Page) => p.getByRole("list", { name: "Locked negatives" }).getByRole("button");
  await slide(page, "print-exposure", 2);
  const first = await savedRecipe(page);
  await page.click("#lock");
  await page.getByText("Day 160D", { exact: true }).click();
  await slide(page, "exposure", -3);
  await slide(page, "yellow", 2);
  const second = await savedRecipe(page);
  await page.click("#lock");
  await page.click("#keep");
  await page.locator(".choice").getByText("Push 1").click();
  const last = await savedRecipe(page), keptPixels = await pixelsOf(page, "Kept print"), labels = await locked(page).allInnerTexts();
  const [download] = await Promise.all([page.waitForEvent("download"), page.click("#save-project")]);
  expect(download.suggestedFilename()).toBe("hdrplus-0006_20160721_220618_556-merged.darkroom.json");
  const text = readFileSync(await download.path(), "utf8");

  const context = await browser.newContext(), fresh = await context.newPage(); // as on another computer
  await fresh.goto("/");
  await expect(status(fresh)).toHaveText("Open a photograph to begin.");
  await fresh.setInputFiles("#recipe", asFile("work.darkroom.json", text));
  await expect(problem(fresh)).toHaveText("Now open hdrplus-0006_20160721_220618_556-merged.dng, the photograph this project was made from.");
  await open(fresh, portrait);
  await expect(problem(fresh)).toContainText("This is not the photograph the project was made from");
  await open(fresh, campfire);
  await expect(locked(fresh)).toHaveCount(2);
  await expect(problem(fresh)).toHaveCount(0);
  expect(await savedRecipe(fresh)).toEqual(last);
  expect(await locked(fresh).allInnerTexts()).toEqual(labels);
  for (const i of [0, 1]) expect(await fresh.locator(".contact canvas").nth(i).evaluate((c: HTMLCanvasElement) => c.getContext("2d")!.getImageData(0, 0, c.width, c.height).data.reduce((most, v, k) => (k % 4 < 3 ? Math.max(most, v) : most), 0))).toBeGreaterThan(100); // not blank
  await expect.poll(() => pixelsOf(fresh, "Kept print")).toBe(keptPixels);
  await locked(fresh).nth(0).click();
  expect(await savedRecipe(fresh)).toEqual(first);
  await locked(fresh).nth(1).click();
  expect(await savedRecipe(fresh)).toEqual(second);
  await context.close();

  // Opened over other work, it adds to the locked negatives and takes none away.
  await page.click("#lock");
  await page.setInputFiles("#recipe", asFile("work.darkroom.json", text));
  await savedRecipe(page);
  await expect(locked(page)).toHaveCount(3);
  // Mistakes change nothing.
  const project = JSON.parse(text);
  const damaged = structuredClone(project), doubled = structuredClone(project), foreign = structuredClone(project);
  damaged.negatives[1].recipe.exposureEV = 40;
  doubled.negatives[1].number = 1;
  foreign.negatives[0].recipe.source.sha256 = "another photo";
  for (const [wrong, message] of [[damaged, "Negative 2"], [doubled, "is not a darkroom recipe or project"], [foreign, "is not a darkroom recipe or project"]] as const) {
    await page.setInputFiles("#recipe", asFile("wrong.json", JSON.stringify(wrong)));
    await expect(problem(page)).toContainText(message);
    expect(await savedRecipe(page)).toEqual(last);
    await expect(locked(page)).toHaveCount(3);
  }
});

test("the contact sheet shows each locked negative as last printed", async ({ page }) => {
  await open(page, campfire);
  const thumb = (i: number) => page.locator(".contact canvas").nth(i);
  // Mean colour of a thumbnail, and of the whole print on screen.
  const mean = (at: Locator) => at.evaluate((c: HTMLCanvasElement) => {
    const { data } = c.getContext("2d")!.getImageData(0, 0, c.width, c.height), sum = [0, 0, 0];
    for (let i = 0; i < data.length; i++) if (i % 4 < 3) sum[i % 4] += data[i];
    return sum.map((v) => v / (data.length / 4));
  });
  const print = page.getByRole("img", { name: "Current print" });
  const same = async (i: number) => expect.poll(async () => {
    const [a, b] = [await mean(thumb(i)), await mean(print)];
    return Math.max(...a.map((v, c) => Math.abs(v - b[c])));
  }).toBeLessThan(1.5);
  await page.click("#lock");
  await same(0);
  const before = await mean(thumb(0));
  await slide(page, "print-exposure", 4); // follows the print while it is on this negative
  await savedRecipe(page);
  await same(0);
  const darker = await mean(thumb(0));
  expect(darker[0]).toBeLessThan(before[0] - 5);
  await page.getByText("Day 160D", { exact: true }).click();
  await savedRecipe(page);
  expect(await mean(thumb(0))).toEqual(darker); // and not when it is not
  await page.click("#lock");
  await same(1);
  // Everything fits: the print is above the sheet, and both are in the window.
  const [top, sheet] = [(await print.boundingBox())!, (await page.locator(".contact").boundingBox())!];
  expect(top.y + top.height).toBeLessThanOrEqual(sheet.y);
  expect(sheet.y + sheet.height).toBeLessThanOrEqual(page.viewportSize()!.height);
  await page.click("#close-up"); // another negative can be looked at in the same place
  await expect(share(page)).toHaveText("Actual pixels, with grain.", { timeout: 60_000 });
  const day = await pixelsOf(page, "Close-up with grain");
  await page.locator(".contact button").nth(0).click();
  await savedRecipe(page);
  await expect(share(page)).toHaveText("Actual pixels, with grain.", { timeout: 60_000 });
  expect(await pixelsOf(page, "Close-up with grain")).not.toBe(day);
  await page.keyboard.press("Escape");
  await page.click("#inspect");
  await expect(page.locator(".contact")).toHaveCount(0);
});

test("an opened recipe can be undone", async ({ page }) => {
  await open(page, campfire);
  const before = await savedRecipe(page);
  await page.setInputFiles("#recipe", asFile("pushed.json", JSON.stringify({ ...before, process: "push-one" })));
  await expect(page.getByRole("radio", { name: "Push 1" })).toBeChecked();
  await page.click("#undo");
  expect((await savedRecipe(page)).resolved!.printPixels).toBe(before.resolved!.printPixels);
});

test("a test strip shows real prints and sets the exposure", async ({ page }) => {
  await open(page, campfire);
  await slide(page, "print-exposure", 2); // +1/3
  const before = await savedRecipe(page);
  await page.click("#strip");
  await expect(page.locator("#strip-status")).toContainText("Click the band");
  const bands = page.locator(".strip button");
  await expect(bands).toHaveText(["−⅔", "−⅙", "+⅓", "+⅚", "+1⅓"]);
  const wrong = await page.getByRole("img", { name: "Test strip" }).evaluate(async (c: HTMLCanvasElement, recipe) => {
    const { width, height } = c, strip = c.getContext("2d")!.getImageData(0, 0, width, height).data;
    let wrong = 0;
    for (let b = 0; b < 5; b++) {
      const print = { ...recipe.print, exposureEV: recipe.print.exposureEV + (b - 2) / 2 };
      const { picture } = await (window as any).darkroomCall({ type: "render", recipe: { ...recipe, print }, longEdge: 1024, draft: false });
      for (let y = 0; y < height; y++)
        for (let x = Math.round((b * width) / 5); x < Math.round(((b + 1) * width) / 5); x++)
          for (let k = 0; k < 4; k++) wrong += Number(strip[4 * (y * width + x) + k] !== picture.pixels[4 * (y * width + x) + k]);
    }
    return wrong;
  }, before);
  expect(wrong).toBe(0);
  await bands.nth(3).click();
  const picked = await savedRecipe(page);
  expect(picked.print.exposureEV).toBeCloseTo(5 / 6, 9);
  expect(picked.resolved!.negative).toBe(before.resolved!.negative);
  await expect(page.locator("output[for=print-exposure]")).toHaveText("+⅚ EV");
  await page.click("#undo");
  expect(await savedRecipe(page)).toEqual(before);
  await slide(page, "print-exposure", 20); // at the end of the slider the bands stay in range
  await savedRecipe(page);
  await page.click("#strip");
  await expect(bands).toHaveText(["+1", "+1½", "+2", "+2½", "+3"]);
  await page.keyboard.press("Escape");
  await expect(page.getByRole("img", { name: "Current print" })).toBeVisible();
});

test("two prints compare side by side and swap", async ({ page }) => {
  await open(page, campfire);
  const normal = await pixelsOf(page, "Current print");
  await page.click("#keep");
  await expect(page.locator("#kept-caption")).toContainText("Same settings");
  await page.getByText("Push 1").click();
  await savedRecipe(page);
  const pushed = await pixelsOf(page, "Current print");
  expect(pushed).not.toBe(normal);
  expect(await pixelsOf(page, "Kept print")).toBe(normal);
  await expect(page.locator("#kept-caption")).toContainText("Development Normal");
  await expect(page.locator("#now-caption")).toContainText("Development Push 1");
  await page.click("#swap");
  expect((await savedRecipe(page)).process).toBe("normal");
  expect([await pixelsOf(page, "Kept print"), await pixelsOf(page, "Current print")]).toEqual([pushed, normal]);
  await page.click("#stop-comparing");
  await expect(page.getByRole("img", { name: "Kept print" })).toHaveCount(0);
  await page.click("#keep");
  await open(page, portrait); // another photograph ends the comparison
  await expect(page.getByRole("img", { name: "Kept print" })).toHaveCount(0);
});

test("close-ups compare too, and swapping them needs no new work", async ({ page }) => {
  await open(page, campfire);
  await page.click("#keep");
  await page.getByText("Push 1").click();
  await savedRecipe(page);
  await page.click("#close-up");
  await expect(page.locator("#kept-caption")).toContainText("Actual pixels, with grain.", { timeout: 90_000 });
  const kept = await pixelsOf(page, "Kept close-up with grain"), now = await pixelsOf(page, "Close-up with grain");
  expect(kept).not.toBe(now);
  await page.click("#swap");
  await expect(share(page)).toHaveText("Actual pixels, with grain.", { timeout: 1500 });
  await expect(page.locator("#kept-caption")).toContainText("Actual pixels, with grain.", { timeout: 1500 });
  expect([await pixelsOf(page, "Kept close-up with grain"), await pixelsOf(page, "Close-up with grain")]).toEqual([now, kept]);
});

test("the inspector follows the spot, the settings and the print", async ({ page }) => {
  await open(page, campfire);
  const before = await call(page, { type: "render", recipe: await savedRecipe(page), longEdge: 1024, draft: false });
  await page.click("#inspect");
  const panel = page.getByRole("region", { name: "Inspector" }), print = page.getByLabel("Current print");
  const rgb = async () => (await page.locator("#spot-rgb").innerText()).match(/\d+/g)!.map(Number);
  await expect(panel.locator("tbody tr")).toHaveCount(3);
  // A bright stretch of ground, then the dark corner.
  const box = (await print.boundingBox())!;
  const go = (x: number, y: number) => page.mouse.click(box.x + x * box.width, box.y + y * box.height);
  const shown = (x: number, y: number) =>
    print.evaluate((c: HTMLCanvasElement, [x, y]) => {
      const d = c.getContext("2d")!.getImageData(Math.floor(x * c.width) - 2, Math.floor(y * c.height) - 2, 5, 5).data;
      return [0, 1, 2].map((k) => d.reduce((sum, v, i) => sum + (i % 4 === k ? v / 25 : 0), 0));
    }, [x, y]);
  for (const [x, y] of [[0.5, 0.85], [0.95, 0.95], [0.3, 0.15]]) {
    const last = await page.locator("#spot-rgb").innerText();
    await go(x, y);
    await expect(page.locator("#spot-rgb")).not.toHaveText(last);
    const read = await rgb(), want = await shown(x, y);
    read.forEach((v, c) => expect(Math.abs(v - want[c])).toBeLessThan(14)); // the print has grain and detail within the spot
  }
  await expect(page.getByLabel("Close-up with grain")).toHaveCount(0);
  // Dragging and the arrow keys move it.
  const marker = page.locator(".marker"), at = () => marker.evaluate((m) => parseFloat((m as HTMLElement).style.left));
  await page.mouse.move(box.x + 0.3 * box.width, box.y + 0.5 * box.height);
  await page.mouse.down();
  await page.mouse.move(box.x + 0.6 * box.width, box.y + 0.5 * box.height, { steps: 5 });
  await page.mouse.up();
  expect(await at()).toBeCloseTo(60, 0);
  await print.focus();
  await page.keyboard.press("ArrowLeft");
  expect(await at()).toBeLessThan(59.8);
  // More print exposure leaves the negative alone. More film exposure does not.
  const column = (n: number) => panel.locator(`tbody td:nth-child(${n})`).allInnerTexts();
  // The table shows what the engine reads under the marker, once it has caught up.
  const spot = await marker.evaluate((m) => [(m as HTMLElement).style.left, (m as HTMLElement).style.top].map((v) => parseFloat(v) / 100));
  const engine = (await call(page, { type: "inspect", recipe: await savedRecipe(page), longEdge: 1024, at: spot })).spot;
  const inStops = (v: number) => `${v < -0.05 ? "−" : v > 0.05 ? "+" : ""}${Math.abs(v).toFixed(1)}`;
  const light = engine.light.map(inStops), negative = engine.film.dye.map((v: number) => v.toFixed(2)), paper = engine.paper.light.map(inStops);
  await expect.poll(async () => [await column(2), await column(3), await column(4)]).toEqual([light, negative, paper]);
  await slide(page, "print-exposure", 3);
  await expect.poll(() => column(4)).not.toEqual(paper);
  expect([await column(2), await column(3)]).toEqual([light, negative]);
  await slide(page, "exposure", 3);
  await expect.poll(() => column(3)).not.toEqual(negative);
  await page.getByText("What is approximate here").click();
  await expect(panel).toContainText("Grain pattern 84217");
  // Only looking: the same recipe still gives the same print, and Escape returns to it.
  await page.keyboard.press("Escape");
  await expect(panel).toHaveCount(0);
  await page.click("#undo"), await page.click("#undo");
  const after = await call(page, { type: "render", recipe: await savedRecipe(page), longEdge: 1024, draft: false });
  expect(after.render.printPixels).toBe(before.render.printPixels);
  // A click on the print opens a close-up again, and that closes the inspector.
  await page.click("#inspect");
  await page.click("#close-up");
  await expect(panel).toHaveCount(0);
  await expect(page.getByLabel("Close-up with grain")).toBeVisible();
});

test("timing: close-up", async ({ page }, info) => {
  await open(page, campfire);
  const r = await call(page, { type: "closeUp", recipe: freshRecipe(), region: [1700, 1300, 512, 512] });
  const again = await call(page, { type: "closeUp", recipe: { ...freshRecipe(), exposureEV: 1 }, region: [1700, 1300, 512, 512] });
  console.log(`[${info.project.name}] 512 px close-up ${(r.milliseconds / 1000).toFixed(1)} s, then one stop brighter ${(again.milliseconds / 1000).toFixed(1)} s, heap ${Math.round(r.heapBytes / 2 ** 20)} MiB`);
  expect(r.milliseconds).toBeLessThan(30_000);
});

test("timing: edits", async ({ page }, info) => {
  await open(page, campfire);
  const p95 = (v: number[]) => v.sort((a, b) => a - b)[Math.floor(v.length * 0.95)];
  const measure = (kind: string, draft: boolean, longEdge = 1024) =>
    page.evaluate(
      async ({ recipe, kind, draft, longEdge }) => {
        const times = [];
        for (let i = 0; i < 100; i++) {
          const r = structuredClone(recipe);
          if (kind === "print") r.print.exposureEV = (i % 50) / 25 - 1 + 0.001;
          else r.exposureEV = (i % 50) / 25 - 1 + 0.001;
          const start = performance.now();
          const reply = await (window as any).darkroomCall({ type: "render", recipe: r, longEdge, draft });
          if (!reply.ok) throw new Error(reply.error);
          times.push(performance.now() - start);
          await new Promise((next) => setTimeout(next, 30)); // as by hand: a processor saving power slows down in such gaps
        }
        return times;
      },
      { recipe: freshRecipe(), kind, draft, longEdge },
    );
  const print = p95(await measure("print", true)), exposure = p95(await measure("exposure", true)), settled = p95(await measure("exposure", false)), sharp = p95(await measure("exposure", false, 1540));
  console.log(`[${info.project.name}] p95 of 100: print ${print.toFixed(0)} ms, exposure ${exposure.toFixed(0)} ms, settled ${settled.toFixed(0)} ms, sharp ${sharp.toFixed(0)} ms`);
  expect(Math.max(settled, sharp)).toBeLessThan(500);
});

test("timing: quick full-size print", async ({ page }, info) => {
  await open(page, campfire);
  const r = await page.evaluate(async (recipe) => {
    const times: number[] = [];
    for (let i = 0; i < 3; i++) {
      const began = performance.now(), r = await (window as any).darkroomCall({ type: "fullSize", recipe, format: "jpeg", quick: true, note: "test" });
      if (!r.ok) throw new Error(r.error);
      times.push(performance.now() - began);
    }
    return times;
  }, freshRecipe());
  console.log(`[${info.project.name}] quick 12 MP prints: ${r.map((t) => (t / 1000).toFixed(1)).join(", ")} s`);
  expect(Math.max(...r)).toBeLessThan(30_000);
});

test("timing: three full-size prints in a row", async ({ page }, info) => {
  test.setTimeout(20 * 60_000);
  await open(page, campfire);
  const hashes = [];
  for (let i = 0; i < 3; i++) {
    const r = await page.evaluate(async (recipe) => {
      const { file, ...reply } = await (window as any).darkroomCall({ type: "fullSize", recipe, format: "png", note: "" });
      const digest = new Uint8Array(await crypto.subtle.digest("SHA-256", await file.arrayBuffer()));
      return { ...reply, bytes: file.size, hash: digest.join() };
    }, freshRecipe());
    expect(r.heapBytes).toBeLessThan(1.5 * 2 ** 30);
    hashes.push(r.hash);
    console.log(`[${info.project.name}] full 12 MP print ${i + 1}: ${(r.milliseconds / 1000).toFixed(0)} s, heap ${Math.round(r.heapBytes / 2 ** 20)} MiB, PNG ${Math.round(r.bytes / 1e6)} MB`);
  }
  expect(new Set(hashes).size).toBe(1);
});

test.describe("on a screen with fine pixels", () => {
  test.use({ deviceScaleFactor: 2, viewport: { width: 1280, height: 900 } });
  test("the settled print and close-ups have one pixel for each screen pixel", async ({ page }) => {
    await open(page, campfire);
    const print = page.getByLabel("Current print");
    const scale = (name: string) => page.getByLabel(name).evaluate((c: HTMLCanvasElement) => (c.getBoundingClientRect().width * devicePixelRatio) / c.width);
    await expect.poll(() => scale("Current print")).toBeCloseTo(1, 2);
    const box = (await print.boundingBox())!;
    expect(await print.evaluate((c: HTMLCanvasElement) => Math.max(c.width, c.height))).toBeGreaterThan(1100);
    // The layout stays still while a setting moves, and the sharp print comes back.
    const before = await print.evaluate((c: HTMLCanvasElement) => c.toDataURL());
    await print.evaluate((c: HTMLCanvasElement) => {
      const sizes: [number, number][] = ((window as any).sizes = []);
      new MutationObserver(() => sizes.push([c.width, c.getBoundingClientRect().width])).observe(c, { attributes: true, attributeFilter: ["width"] });
    });
    await slide(page, "print-exposure", 1);
    await expect.poll(() => page.evaluate(() => (window as any).sizes.length)).toBeGreaterThan(1);
    await expect.poll(() => scale("Current print")).toBeCloseTo(1, 2);
    const sizes: [number, number][] = await page.evaluate(() => (window as any).sizes);
    expect(Math.min(...sizes.map(([pixels]) => pixels))).toBe(1024);
    for (const [, shown] of sizes) expect(Math.abs(shown - box.width)).toBeLessThan(1);
    expect(await print.evaluate((c: HTMLCanvasElement) => c.toDataURL())).not.toBe(before);
    await print.click();
    expect(await scale("Close-up with grain")).toBeCloseTo(1, 2);
  });
});
