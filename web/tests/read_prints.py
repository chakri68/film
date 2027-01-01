"""Read a print saved as PNG, TIFF and JPEG with Pillow and libtiff, and compare them. Prints JSON."""
import io, json, struct, sys
from PIL import Image, ImageChops, ImageCms, ImageStat

png, tif, jpg = sys.argv[1:]
a, b, c = Image.open(png).convert("RGB"), Image.open(tif), Image.open(jpg)
raw = open(tif, "rb").read()
tags = b.tag_v2
start, count = tags[273][0], tags[279][0]
deep = struct.unpack(f"<{count // 2}H", raw[start:start + count])
eight = a.tobytes()
profiles = [ImageCms.ImageCmsProfile(io.BytesIO(x.info["icc_profile"])) for x in (b, c)]
ramp = Image.new("RGB", (256, 4))
ramp.putdata([(v, v, v) for v in range(256)] + [(v, 0, 0) for v in range(256)] + [(0, v, 0) for v in range(256)] + [(128, 255 - v, v) for v in range(256)])
error = 0
for p in profiles:
    out = ImageCms.profileToProfile(ramp, p, ImageCms.createProfile("sRGB"))
    error = max(error, max(hi for _, hi in ImageChops.difference(ramp, out).getextrema()))
print(json.dumps({
    "size": [a.size, b.size, c.size],
    "tiffBits": list(tags[258]),
    "tiffAgainstPng": max(abs(d / 257 - e) for d, e in zip(deep, eight)),
    "tiffFiner": any(d % 257 for d in deep),
    "jpegAgainstPng": max(ImageStat.Stat(ImageChops.difference(a, c.convert("RGB"))).mean),
    "profileError": error,
    "private": [str(x) for im in (a, b, c) for x in im.getexif() if x in (0x8825, 0x010F, 0x0110)],
}))
