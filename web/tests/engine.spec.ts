import { expect, test, type Page } from "@playwright/test";
import { execFileSync } from "node:child_process";
import { readdirSync, readFileSync } from "node:fs";
import { join } from "node:path";

const root = join(import.meta.dirname, "../..");
const raws = join(root, "fixtures/raw");
const native = (...args: string[]) =>
  JSON.parse(execFileSync(join(root, "build-native/core/darkroom"), args, { stdio: ["ignore", "pipe", "ignore"] }).toString());
const call = (page: Page, request: object) =>
  page.evaluate(async (r) => {
    const { preview, ...reply } = await (window as any).darkroomCall(r);
    return reply;
  }, request);

let foreign: string[];
test.beforeEach(async ({ page }) => {
  foreign = [];
  page.on("request", (r) => {
    if (!r.url().startsWith("http://localhost:4173/") && !r.url().startsWith("data:")) foreign.push(r.url());
  });
  await page.goto("/");
  await expect(page.locator("#status")).toHaveText("Engine ready.");
});
test.afterEach(() => expect(foreign).toEqual([]));

for (const process of ["normal", "push-one", "pull-one"])
  test(`wedge matches native: ${process}`, async ({ page }) => {
    const { rows } = await call(page, { type: "wedge", process });
    const want = native("wedge", join(root, "profiles"), process);
    expect(rows.length).toBe(33);
    let worst = 0;
    rows.forEach((row: any, i: number) => {
      for (const key of ["optimised", "proof", "negativeDensity"])
        row[key].forEach((v: number, c: number) => (worst = Math.max(worst, Math.abs(v - want[i][key][c]))));
    });
    expect(worst).toBeLessThan(1e-9);
  });

for (const name of readdirSync(raws))
  test(`decodes like native: ${name}`, async ({ page }, info) => {
    await page.setInputFiles("#file", join(raws, name));
    await expect(page.locator("#status")).toContainText("Decoded in", { timeout: 60_000 });
    const got = JSON.parse((await page.locator("#manifest").textContent())!);
    const want = native("decode", join(raws, name));
    for (const key of ["camera", "layout", "sizes", "opcodes", "warnings", "blockers", "clipping", "corrections"])
      expect(got[key], key).toEqual(want[key]);
    await expect(page.locator("#preview")).toBeVisible();
    console.log(`[${info.project.name}] ${name}: ${await page.locator("#status").textContent()}`);
  });

test("bad files give an error and the engine keeps working", async ({ page }) => {
  const good = readFileSync(join(raws, readdirSync(raws)[0]));
  for (const [name, buffer] of [
    ["half.dng", good.subarray(0, good.length / 2)],
    ["empty.dng", Buffer.alloc(0)],
    ["notes.dng", Buffer.from("hello ".repeat(2000))],
  ] as const) {
    await page.setInputFiles("#file", { name, mimeType: "application/octet-stream", buffer });
    await expect(page.locator("#status"), name).toContainText("Could not open this file.");
    await expect(page.locator("#preview")).toBeHidden();
  }
  await page.setInputFiles("#file", { name: "good.dng", mimeType: "application/octet-stream", buffer: good });
  await expect(page.locator("#status")).toContainText("Decoded in", { timeout: 60_000 });
});

test("works after the network goes away", async ({ page, context }) => {
  await context.setOffline(true);
  await page.setInputFiles("#file", join(raws, readdirSync(raws)[0]));
  await expect(page.locator("#status")).toContainText("Decoded in", { timeout: 60_000 });
});

test("three full frames stay under the memory budget", async ({ page }, info) => {
  const sums = [];
  for (let i = 0; i < 3; i++) {
    const r = await call(page, { type: "frame", width: 4080, height: 3072 });
    expect(r.ok, r.error).toBe(true);
    expect(r.heapBytes).toBeLessThan(1.5 * 2 ** 30);
    sums.push(r.frame.checksum);
    console.log(`[${info.project.name}] frame ${i + 1}: ${(r.milliseconds / 1000).toFixed(1)} s, heap ${Math.round(r.heapBytes / 2 ** 20)} MiB`);
  }
  expect(new Set(sums).size).toBe(1);
});
