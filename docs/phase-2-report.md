# Phase 2 report: the reference print

1 January 2027. Engine 0.5.0. AMD Ryzen 7 5800U, on battery in its balanced mode, Linux, Chrome and Playwright Firefox.

Phase 2 asks for spectral exposure, scattering, stochastic grains, spectral paper and an inspector. Its exit condition is a convergence report on crops and an end-to-end full-resolution export. Both are met, within the limits below.

| Part | State | Where |
| --- | --- | --- |
| Spectral exposure | Done. The spectrum is a guess from three values | `phase-2b-light.md` |
| Scattering | Done | `test_darkroom` |
| Stochastic grains | Done, without depth in the emulsion | `phase-2a-report.md` |
| Spectral paper | Done. Prints use a table sampled from the spectral model; the inspector uses the model itself | `inspector.md` |
| Inspector | Done | `inspector.md` |
| Full-resolution export | Three 12 MP prints in a row in each browser, identical within a browser, 702 MiB | below |

## Convergence

Average of eight seeds with identical grains, 96 × 96 pixels. Print values are encoded, 0 to 1. The program uses 16 samples.

| Patch | | 1 | 4 | 16 | 64 | 256 |
| --- | --- | --- | --- | --- | --- | --- |
| Normal, wall | mean | 0.4573 | 0.4579 | 0.4578 | 0.4579 | 0.4579 |
| | variance | 0.000722 | 0.000446 | 0.000412 | 0.000412 | 0.000412 |
| Push, wall | mean | 0.7336 | 0.7340 | 0.7340 | 0.7340 | 0.7340 |
| | variance | 0.00123 | 0.000753 | 0.0007 | 0.000699 | 0.000699 |

Two refinements in a row, 16 to 64 and 64 to 256, change the mean by less than 0.005 and the variance by less than 3%, here and on a hard edge. The specification proposes a 512-pixel crop; these are smaller.

## The pattern of the grain

Power by size of detail, green layer at mid grey, against the coarsest detail:

| Detail | 126 µm | 43 | 23 | 16 | 10 | 6 | 4.5 |
| --- | --- | --- | --- | --- | --- | --- | --- |
| Normal | 1.00 | 0.99 | 0.93 | 0.86 | 0.67 | 0.37 | 0.18 |
| Push, same exposure | 1.00 | 1.00 | 0.94 | 0.86 | 0.65 | 0.33 | 0.14 |
| Push, same density | 1.00 | 1.01 | 0.94 | 0.87 | 0.65 | 0.32 | 0.14 |

- Coarse power agrees with the model's variance within 10% in every layer. Power falls steadily, and nothing stands out at the 16 µm cells that seed the grains.
- At the same exposure a push raises the green variance by 32%. At the same density it raises it by only 6%, with slightly coarser grain. So in this model most of the added graininess comes with the added density. This follows from synthetic parameters and is not evidence about a real film.

## Speed

| 95th percentile of 100 changes | Target | Chrome | Firefox |
| --- | --- | --- | --- |
| Print slider | 33 ms | 20 ms | 22 ms |
| Exposure slider | 100 ms | 52 ms | 56 ms |
| Settled, 1,024 px | 500 ms | 52 ms | 58 ms |
| Settled, sharp, 1,540 px | 500 ms | 114 ms | 120 ms |
| 512 px close-up | 30 s | 6.3 s | 6.9 s |
| 12 MP print | no crash | 89 to 96 s | 79 to 85 s |

The print slider had been taking about 50 ms in Chrome whenever the processor was saving power, which earlier notes put down to heat. The per-pixel step is now faster, and a slow-clock run gives about 30 ms. At most 9 values in 2 million differ from before, each by 1 of 255. The speed test now pauses between changes, as a hand does.

## Not done

- No RAW file from a plain Pixel 8 has been tested. One from a Pixel 8 Pro has, in daylight: see below.
- Camera noise is reduced before the film only in DNG files that state its strength (added later, see `noise-and-vivid.md`). In other files camera noise and film grain add up.
- Grains have no depth, and the layers do not influence each other.
- The grain figures above are from before engine 0.8.0, which changed how grain depends on exposure. See `decisive-comparison.md`.
- Metering from a patch and dithering were added later, see `metering.md` and `dithering.md`. So were exposure brackets, see `brackets.md`.
- Nothing here was compared with real film or paper.

## A Pixel 8 Pro file

Engine 0.5.1. Newer Pixels give the white balance as the colour of the light (the DNG tag AsShotWhiteXY) instead of camera values. The decoder did not see it, so **Match camera** printed green and the highlight estimate worked from a wrong neutral. It is now read and turned into camera values with the file's own colour matrices. A grey cloth in the test photo comes out neutral. The file's optional lens-distortion correction is still not applied, and the app says so.

Engine 0.5.2 also uses a DNG's forward matrices when it has them, as the DNG specification asks. Of the ten test files only the Pixel 8 Pro's has, and there colours move by about 1 unit of colour strength.
