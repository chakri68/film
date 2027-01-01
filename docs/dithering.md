# Dithering

1 January 2027. Engine 0.7.0.

Rounding a print to 8 bits can turn a smooth gradient into bands. Grain hides them if it varies by about half a level or more. On a perfectly smooth grey ramp, the error that rounding leaves in the average of each brightness was (rms, in levels of 255):

| Output level | Preview 1024, before | after | Full size, before | after |
|---|---|---|---|---|
| 2-8 | 0.174 | 0.008 | 0.070 | 0.020 |
| 8-20 | 0.201 | 0.009 | 0.127 | 0.019 |
| 20-248 | 0.010-0.012 | 0.010-0.011 | 0.020-0.021 | 0.020-0.021 |
| 248-253 | 0.049 | 0.010 | 0.021 | 0.021 |
| 253-255 | 0.214 | 0.006 | 0.151 | 0.016 |

About 0.01 (preview) and 0.02 (full size) is as low as this test can see. So grain already did the job in the midtones, but not in night skies and next to paper white.

Each pixel now rounds down after adding its own fixed amount between 0 and 1 (the R2 sequence, shifted for each colour). Nothing changes by more than one level, and pure black and white stay pure. The amount depends on the place in the whole frame, so tiles join and a close-up matches the full print. It covers previews, the light table, close-ups and full-size JPEG and PNG. 16-bit TIFF is rounded as before, as its steps are 257 times finer.

Limits:

- JPEG rounds again while compressing. At quality 95 it leaves about 0.5 levels at output 8-20 with dithering and 0.6 without. Quality 98 gave 0.45 for 1.8 times the size, so 95 stays. PNG (4% larger than before on the ramp) and TIFF keep the full benefit.
- Prints differ from engine 0.6.0 by up to one level, so recipes saved earlier say they came from another version.
