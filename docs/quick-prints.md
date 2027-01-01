# Quick full-size prints

2 January 2027. Phase 3. Accurate prints are unchanged, so the engine version stays the same.

**Save full size…** offers **Accurate**, which draws every grain, and **Quick**, which does not. Accurate is chosen every time the panel opens. A quick print says so in its file name and inside the file.

| 12 MP campfire | Accurate | Quick |
| --- | --- | --- |
| Chrome | 57 to 58 s | 2.9 to 3.7 s |
| Firefox | 53 to 57 s | 3.1 to 4.4 s |

Measured on a reasonably cool laptop for Accurate. When it is hot, Accurate takes up to 80 s and Quick up to 5 s.

## How it works

Light, glow, film curves and the print are the same as in the accurate print. Only the grains are replaced. Each pixel gets the average dye for its light, plus a random part. The grain model gives the strength of that part for each layer, exposure and development, and the size of the dye clouds and the lens give its softness. Nothing is tuned by eye.

## How close it is

- **Even greys**, 36 combinations of print size (4,000 to 12,000 px), development and exposure: brightness within 0.35 of 255 levels and grain strength within about 4%.
- **Strongly coloured greys**, the same ones lit as if by tungsten: brightness within 1 level and grain strength within about 8%. The red layer is the worst one.
- **Two photographs at 12 MP**, averaged over 32 × 32 pixels: 0.2 and 0.35 levels apart on average, at most 2.1. Part of that is chance, because the two grain patterns differ.
- Single pixels differ by about 3 levels on average, also because the patterns differ.

## Where it differs

- The pattern is not the one in close-ups.
- Each pixel varies along a bell curve. Real grains are lopsided where there are few of them, as in deep shadows of very large prints.
- Inside one pixel, the accurate print averages light after film and paper have responded to each grain. The quick one averages the dye first, which is the likely cause of the small differences in brightness.

Close-ups are always drawn grain by grain.
