# HDR and wide colours in phone pictures

1 January 2027. Engine 0.5.0.

Recent phones save an ordinary JPEG with two extras: a Display P3 profile, and a small second picture (the gain map, "Ultra HDR") saying how much brighter each place was. Until now the app squeezed the colours into sRGB and ignored the gain map.

## What happens now

- **Colours.** With a wide profile the picture is read as Display P3 and its numbers go to the film with the P3 primaries. Any profile with a stronger red than sRGB's counts as wide; the browser converts it to P3. A browser that cannot hold wide colours falls back to sRGB.
- **Highlights.** The gain map is turned upright, read smoothly between its samples and applied to the light. The gain of its least brightened tenth is taken as none, so plain places keep their exposure, even below a large bright sky.
- **Clipped places.** The highlight estimate still works from the plain picture's values, as those tell what was clipped. Recorded extra light counts towards its cap of 3 stops.
- **Damage.** An unreadable gain map, or one of another shape, is ignored and the plain picture opens.

The photo's description says how many stops of extra highlight were found.

## Flames without pink

The extra light uncovered a fault in the highlight estimate. Where every channel was clipped and the light's colour was too strong for the cap, each channel was held within its own limits, which shifted the hue: a candle's core turned faintly pink. The colour is now mixed with just enough white to fit.

## Results

- Two candlelight portraits from a Pixel 8 hold 1.0 and 1.1 stops of extra highlight. The candle and its glass print brighter; the average change over the frame is about 1 of 255. Chrome and Firefox print them identically.
- The flame fix was compared on 22 test files without gain maps: no pixel of a 640-pixel print changed by more than 1 of 255.

## Limits

- Only JPEGs with an `hdrgm` gain map are read. HEIC and AVIF gain maps, and the newer ISO 21496-1 form without `hdrgm` data, are not.
- A coloured gain map is averaged to grey.
- Where more than nine tenths of the frame was brightened, the rest would come out darker. The bright-sky case was checked with a made-up picture, not a photograph.
- Prints are still saved in sRGB.
