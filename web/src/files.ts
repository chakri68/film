// Finished picture files: an sRGB profile and a description in each, and never a place or a camera.
import type { Sheet } from "./crew";
import { RECIPE_MARK, type FileFormat } from "./recipe";

const ascii = (s: string) => Uint8Array.from(s, (c) => c.charCodeAt(0));
function join(parts: Uint8Array[]) {
  const out = new Uint8Array(parts.reduce((n, p) => n + p.length, 0));
  let at = 0;
  for (const p of parts) out.set(p, at), (at += p.length);
  return out;
}
const big = (...values: number[]) => {
  const b = new Uint8Array(4 * values.length), view = new DataView(b.buffer);
  values.forEach((v, i) => view.setUint32(4 * i, v >>> 0));
  return b;
};

// Primaries adapted from D65 to D50 with the Bradford method, as the print itself is.
const SRGB = [[0.4360747, 0.2225045, 0.0139322], [0.3850649, 0.7168786, 0.0971045], [0.1430804, 0.0606169, 0.7141733]];
// A version 2 matrix profile, made here so that no one else's file is needed. All use the sRGB tone curve.
export function profile(title = "sRGB", primaries = SRGB) {
  const xyz = (...v: number[]) => join([ascii("XYZ "), big(0, ...v.map((x) => Math.round(x * 65536)))]);
  const points = 1024, curve = new Uint8Array(12 + 2 * points), view = new DataView(curve.buffer);
  curve.set(ascii("curv")), view.setUint32(8, points);
  for (let i = 0; i < points; i++) {
    const v = i / (points - 1);
    view.setUint16(12 + 2 * i, Math.round(65535 * (v <= 0.04045 ? v / 12.92 : ((v + 0.055) / 1.055) ** 2.4)));
  }
  const name = ascii(`${title}\0`);
  const tags: [string, Uint8Array][] = [
    ["desc", join([ascii("desc"), big(0, name.length), name, new Uint8Array(78)])],
    ["cprt", ascii("text\0\0\0\0No copyright, use freely\0")],
    ["wtpt", xyz(0.9642, 1, 0.8249)],
    ["rXYZ", xyz(...primaries[0])], ["gXYZ", xyz(...primaries[1])], ["bXYZ", xyz(...primaries[2])],
    ["rTRC", curve], ["gTRC", curve], ["bTRC", curve],
  ];
  const table: Uint8Array[] = [big(tags.length)], data: Uint8Array[] = [], placed = new Map<Uint8Array, number>();
  let at = 128 + 4 + 12 * tags.length;
  for (const [tag, body] of tags) {
    if (!placed.has(body)) {
      placed.set(body, at);
      const padded = new Uint8Array(Math.ceil(body.length / 4) * 4);
      padded.set(body), data.push(padded), (at += padded.length);
    }
    table.push(ascii(tag), big(placed.get(body)!, body.length));
  }
  const header = new Uint8Array(128), h = new DataView(header.buffer);
  h.setUint32(0, at), h.setUint32(8, 0x02100000);
  header.set(ascii("mntrRGB XYZ "), 12);
  [2027, 1, 1].forEach((v, i) => h.setUint16(24 + 2 * i, v));
  header.set(ascii("acsp"), 36);
  header.set(big(63190, 65536, 54061), 68); // D50
  return join([header, ...table, ...data]);
}

// Baseline TIFF, not compressed. Everything but the picture comes first, so the recipe is quick to find.
export function tiff({ width, height, bytes }: Sheet, note: string): Blob {
  const text = ascii(`${note}\0`), software = ascii("Darkroom\0"), icc = profile();
  const SHORT = 3, LONG = 4, count = 15, start = 8 + 2 + 12 * count + 4;
  const extra: Uint8Array[] = [];
  let at = start;
  const put = (data: Uint8Array) => {
    const here = at, padded = new Uint8Array(data.length + (data.length & 1));
    padded.set(data), extra.push(padded), (at += padded.length);
    return here;
  };
  const shorts = (...v: number[]) => new Uint8Array(new Uint16Array(v).buffer), longs = (...v: number[]) => new Uint8Array(new Uint32Array(v).buffer);
  const entries: [number, number, number, number][] = [
    [256, LONG, 1, width], [257, LONG, 1, height], [258, SHORT, 3, put(shorts(16, 16, 16))], [259, SHORT, 1, 1], [262, SHORT, 1, 2],
    [270, 2, text.length, put(text)], [273, LONG, 1, 0], [277, SHORT, 1, 3], [278, LONG, 1, height], [279, LONG, 1, bytes.length],
    [282, 5, 1, put(longs(300, 1))], [283, 5, 1, put(longs(300, 1))], [296, SHORT, 1, 2], [305, 2, software.length, put(software)],
    [34675, 7, icc.length, put(icc)],
  ];
  entries.find(([tag]) => tag === 273)![3] = at;
  const head = new Uint8Array(start), view = new DataView(head.buffer);
  head.set(ascii("II*\0")), view.setUint32(4, 8, true), view.setUint16(8, count, true);
  entries.forEach(([tag, type, n, value], i) => {
    const p = 10 + 12 * i;
    view.setUint16(p, tag, true), view.setUint16(p + 2, type, true), view.setUint32(p + 4, n, true), view.setUint32(p + 8, value, true);
  });
  return new Blob([head, ...(extra as Uint8Array<ArrayBuffer>[]), bytes], { type: "image/tiff" }); // the engine's 16-bit values are little-endian too
}

function crc(data: Uint8Array) {
  let c = ~0;
  for (const b of data) {
    c ^= b;
    for (let k = 0; k < 8; k++) c = (c >>> 1) ^ (c & 1 ? 0xedb88320 : 0);
  }
  return ~c >>> 0;
}
async function png(blob: Blob, note: string) {
  const file = new Uint8Array(await blob.slice(0, 4096).arrayBuffer()), view = new DataView(file.buffer), end = 8 + 25; // after the header
  const chunk = (name: string, data: Uint8Array) => join([big(data.length), ascii(name), data, big(crc(join([ascii(name), data])))]);
  let tagged = false;
  for (let p = end; p + 8 <= file.length; p += 12 + view.getUint32(p)) {
    const name = String.fromCharCode(...file.subarray(p + 4, p + 8));
    if (name === "IDAT") break;
    tagged ||= name === "iCCP" || name === "sRGB" || name === "cICP";
  }
  const added = join([...(tagged ? [] : [chunk("sRGB", new Uint8Array([1]))]), chunk("tEXt", ascii(`Description\0${note}`))]);
  return new Blob([blob.slice(0, end), added, blob.slice(end)], { type: blob.type });
}
async function jpeg(blob: Blob, note: string) {
  const file = new Uint8Array(await blob.slice(0, 65536).arrayBuffer()), view = new DataView(file.buffer);
  const segment = (kind: number, data: Uint8Array) => join([new Uint8Array([0xff, kind, (data.length + 2) >> 8, (data.length + 2) & 255]), data]);
  let after = 2, tagged = false;
  for (let p = 2; p + 4 <= file.length && file[p] === 0xff && file[p + 1] !== 0xda; p += 2 + view.getUint16(p + 2)) {
    if (file[p + 1] === 0xe0) after = p + 2 + view.getUint16(p + 2); // JFIF has to stay first
    tagged ||= file[p + 1] === 0xe2 && String.fromCharCode(...file.subarray(p + 4, p + 15)) === "ICC_PROFILE";
  }
  const added = join([...(tagged ? [] : [segment(0xe2, join([ascii("ICC_PROFILE\0"), new Uint8Array([1, 1]), profile()]))]), segment(0xfe, ascii(note))]);
  return new Blob([blob.slice(0, after), added, blob.slice(after)], { type: blob.type });
}
export async function finished(sheet: Sheet, format: FileFormat, note: string): Promise<Blob> {
  if (format === "tiff") return tiff(sheet, note);
  const canvas = new OffscreenCanvas(sheet.width, sheet.height);
  canvas.getContext("2d")!.putImageData(new ImageData(new Uint8ClampedArray(sheet.bytes.buffer), sheet.width, sheet.height), 0, 0);
  const blob = await canvas.convertToBlob({ type: `image/${format}`, quality: 0.95 });
  if (blob.type !== `image/${format}`) throw new Error("This browser could not write the file.");
  return format === "png" ? png(blob, note) : jpeg(blob, note);
}

// The recipe inside a file saved with one, or undefined.
export async function recipeIn(file: Blob) {
  const text = new TextDecoder("latin1").decode(await file.slice(0, 131072).arrayBuffer()), at = text.indexOf(RECIPE_MARK);
  const [, length] = at < 0 ? [] : (/^(\d+):/.exec(text.slice(at + RECIPE_MARK.length)) ?? []);
  if (!length) return undefined;
  const from = at + RECIPE_MARK.length + length.length + 1;
  return text.slice(from, from + Number(length));
}
