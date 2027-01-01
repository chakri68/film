// What a finished JPEG holds besides its plain picture: a colour profile, and for phone photographs in the
// Ultra HDR format a second, small picture of how much brighter each place really was.
export interface Extras {
  wide: boolean; // colours beyond sRGB
  orientation: number; // as in EXIF, 1 to 8
  gain?: { picture: Blob; min: number; max: number; gamma: number; offsetPlain: number; offsetHdr: number };
}

const text = (b: Uint8Array) => new TextDecoder("latin1").decode(b);
function* segments(data: Uint8Array) {
  const view = new DataView(data.buffer, data.byteOffset, data.byteLength);
  for (let p = 2; p + 4 <= data.length && data[p] === 0xff && data[p + 1] !== 0xda; ) {
    const length = view.getUint16(p + 2);
    yield { kind: data[p + 1], at: p + 4, body: data.subarray(p + 4, p + 2 + length) };
    p += 2 + length;
  }
}
// Directory entries of a TIFF structure: tag to value, or to the place of the value when it is long.
function directory(b: Uint8Array) {
  const view = new DataView(b.buffer, b.byteOffset, b.byteLength), little = b[0] === 0x49, entries = new Map<number, { count: number; value: number; short: number }>();
  const start = view.getUint32(4, little);
  for (let i = 0; i < view.getUint16(start, little); i++) {
    const p = start + 2 + 12 * i;
    entries.set(view.getUint16(p, little), { count: view.getUint32(p + 4, little), value: view.getUint32(p + 8, little), short: view.getUint16(p + 8, little) });
  }
  return { entries, view, little };
}
// A wide profile has a stronger red than sRGB's, whose red has X = 0.436.
function isWide(profile: Uint8Array) {
  const view = new DataView(profile.buffer, profile.byteOffset, profile.byteLength);
  for (let i = 0; i < view.getUint32(128); i++) {
    const p = 132 + 12 * i;
    if (text(profile.subarray(p, p + 4)) === "rXYZ") return view.getInt32(view.getUint32(p + 4) + 8) / 65536 > 0.47;
  }
  return false;
}
// One value or one per colour, as an attribute or a list. The average serves for a grey map.
function setting(xmp: string, name: string, fallback: number) {
  const found = new RegExp(`hdrgm:${name}="([^"]+)"`).exec(xmp)?.[1] ?? new RegExp(`<hdrgm:${name}>([\\s\\S]*?)</hdrgm:${name}>`).exec(xmp)?.[1].replace(/<[^>]+>/g, " ");
  const values = (found ?? "").trim().split(/[\s,]+/).map(Number).filter((v, i, all) => all[i] !== undefined && Number.isFinite(v));
  return found?.trim() && values.length ? values.reduce((a, b) => a + b, 0) / values.length : fallback;
}

// Damaged or unknown extras are ignored: the plain picture still opens.
export function extrasOf(buffer: ArrayBuffer): Extras {
  const data = new Uint8Array(buffer), out: Extras = { wide: false, orientation: 1 };
  if (data[0] !== 0xff || data[1] !== 0xd8) return out;
  const attempt = (f: () => void) => {
    try {
      f();
    } catch {
      /* ignored, see above */
    }
  };
  attempt(() => {
    for (const { kind, at, body } of segments(data)) {
      const name = text(body.subarray(0, 12));
      if (kind === 0xe2 && name.startsWith("ICC_PROFILE")) attempt(() => (out.wide ||= isWide(body.slice(14))));
      if (kind === 0xe1 && name.startsWith("Exif\0")) attempt(() => (out.orientation = directory(body.slice(6)).entries.get(0x0112)?.short ?? 1));
      if (kind === 0xe2 && name.startsWith("MPF\0"))
        attempt(() => {
          const mpf = body.slice(4), { entries, view, little } = directory(mpf), list = entries.get(0xb002)!;
          for (let p = list.value + 16; p < list.value + list.count; p += 16) {
            const size = view.getUint32(p + 4, little), from = at + 4 + view.getUint32(p + 8, little), part = data.subarray(from, from + size);
            const xmp = [...segments(part)].filter((s) => s.kind === 0xe1).map((s) => text(s.body)).find((t) => t.includes("hdrgm:GainMapMax"));
            if (!xmp || /BaseRenditionIsHDR\W+True/i.test(xmp)) continue;
            out.gain = {
              picture: new Blob([part.slice()], { type: "image/jpeg" }), min: setting(xmp, "GainMapMin", 0), max: setting(xmp, "GainMapMax", 1), gamma: setting(xmp, "Gamma", 1),
              offsetPlain: setting(xmp, "OffsetSDR", 1 / 64), offsetHdr: setting(xmp, "OffsetHDR", 1 / 64),
            };
          }
        });
    }
  });
  return out;
}

// The map in stops, turned upright like the picture. Undefined when it does not belong to a picture of this shape.
export async function gainStops({ gain, orientation }: Extras, width: number, height: number) {
  if (!gain || !(gain.max > gain.min) || !(gain.gamma > 0)) return undefined;
  let map: ImageBitmap;
  try {
    map = await createImageBitmap(gain.picture, { colorSpaceConversion: "none" });
  } catch {
    return undefined;
  }
  const turned = orientation >= 5, w = turned ? map.height : map.width, h = turned ? map.width : map.height;
  if (Math.abs((w / h) * (height / width) - 1) > 0.03) return undefined;
  const context = new OffscreenCanvas(w, h).getContext("2d")!;
  const turns: Record<number, [number, number, number, number, number, number]> = {
    2: [-1, 0, 0, 1, w, 0], 3: [-1, 0, 0, -1, w, h], 4: [1, 0, 0, -1, 0, h], 5: [0, 1, 1, 0, 0, 0], 6: [0, 1, -1, 0, w, 0], 7: [0, -1, -1, 0, w, h], 8: [0, -1, 1, 0, 0, h],
  };
  if (turns[orientation]) context.setTransform(...turns[orientation]);
  context.drawImage(map, 0, 0);
  map.close();
  const { data } = context.getImageData(0, 0, w, h), stops = new Float32Array(w * h);
  for (let i = 0; i < stops.length; i++) stops[i] = gain.min + (gain.max - gain.min) * ((data[4 * i] + data[4 * i + 1] + data[4 * i + 2]) / 765) ** (1 / gain.gamma);
  return { width: w, height: h, stops };
}
