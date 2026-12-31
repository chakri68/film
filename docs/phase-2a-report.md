# Phase 2a report: grain, push and pull

31 December 2026. AMD Ryzen 7 5800U (8 cores), Linux, Chrome 159 and Playwright Firefox 162.0.1.

Film is now made of individual grains. Each has a place on the film, a size, a sensitivity and a fixed chance of developing. Close-ups and full-size prints use them. The small live preview does not, and says so.

## Measurements

| Check | Target | Chrome | Firefox |
| --- | --- | --- | --- |
| 512 px close-up, first | 30 s | 6.2 s | 6.7 s |
| Close-up after a change of exposure | 30 s | 5.0 s | 4.5 s |
| Full 12 MP print, three in a row | no crash | 98 to 99 s | 89 to 90 s |
| Peak engine memory, eight helpers included | 1.5 GiB | 702 MiB | 702 MiB |
| Cancel a full-size print | 1 s | under 1 s | under 1 s |
| Print slider, 95th percentile of 100 | 33 ms | 31 ms | 30 ms |
| Exposure slider | 100 ms | 65 ms | 58 ms |
| Settled preview | 500 ms | 57 ms | 58 ms |

The three full-size files were identical within each browser. Memory leaves out the finished picture and its PNG, which the browser holds.

The native command line prints a 12 MP night frame in 74 s with 458 MiB (target: under 5 minutes).

Time depends on film area and brightness, not on pixels: every full frame holds the same film, so a small picture takes as long to print as a large one.

## Convergence

A plain wall and a hard edge, 96 × 96 pixels at 9 µm, average of eight seeds with identical grains. Print values are encoded, 0 to 1.

| Samples per pixel | Normal, wall: mean | variance | Push, wall: mean | variance |
| --- | --- | --- | --- | --- |
| 1 | 0.4542 | 0.000676 | 0.7296 | 0.00118 |
| 4 | 0.4547 | 0.000418 | 0.7300 | 0.000728 |
| 16 | 0.4547 | 0.000385 | 0.7300 | 0.000676 |
| 64 | 0.4547 | 0.000386 | 0.7300 | 0.000675 |

From 16 to 64 samples the variance changes by less than 3% and the mean dye by less than 0.005, on both patches. The program uses 16. The specification asks for two successive refinements inside those limits. Only the last one, 16 to 64, is.

## What was checked

- The average over many grains follows every characteristic curve within 0.0007 dye amount.
- Uniform fields at five exposures, three processes and eight seeds: the mean is within 0.005, the variance agrees with theory, the layers are independent, and nothing repeats at the 16 µm cells that seed the grains. The full radial power spectrum was not measured.
- A push, or more exposure, only adds grains. Every grain developed before is still there.
- Pushing at equal exposure raises granularity variance by 27% to 66%, most in the shadows.
- Tiles agree with the whole frame within 0.00002 dye, including edges and corners.
- Browser and native close-ups agree within 1 level of 255 on at least 99.99% of values.

At mid grey, granularity through a 48 µm circle is 0.008 for red and green and 0.011 for blue. These values were chosen by eye and are not a measurement of any film.

## The look

Checked by eye on a campfire RAW file and two Pexels portraits. Underexposing by a stop and printing lighter gives milky, grey blacks. Underexposing and pushing keeps the blacks and adds contrast. This is the comparison the specification calls decisive, and the three results differ in the expected ways. The curves are synthetic, so it shows consistency and not that a real film does this.

## Edge colour, fixed on 1 January 2027

The first full-size prints showed thin orange lines, one or two pixels wide, around flames. The cause was in reading the RAW file. The demosaicing shared green detail with red and blue before white balance, and this sensor's blue reads 0.35 of green in white light, so blue was corrected almost three times too much.

It now balances first and follows edges. Six Pexels pictures, halved in size and sampled through a synthetic sensor with those sensitivities, measured against the originals:

| Method | Error (PSNR) | False colour, 99th percentile of 255 |
| --- | --- | --- |
| Before | 29.5 to 36.5 dB | 25 to 61 |
| Balanced first | 32.3 to 39.2 dB | 14 to 41 |
| Balanced and edge-following, now used | 35.6 to 43.1 dB | 10 to 28 |

These tests had no noise and no clipping. Opening a RAW file takes about 0.1 s longer. Fine repeating detail such as fabric can still show some false colour. The timings above were measured before this change, which does not touch the grain.

## Limits

- Light still reaches the film through a fitted matrix, and the print through a sampled table (65³ here, 33³ in the preview). Direct spectral versions of both, and the inspector, are left for Phase 2b.
- Grains have no depth in the emulsion, and the layers do not influence each other.
- The enlarger blur is applied to dye instead of light, which is close for small differences only.
- Full-size files are 8-bit PNG without an embedded profile. 16-bit TIFF is not built.
- No Pixel 8 file has been tested.
