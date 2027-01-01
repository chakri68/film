# The decisive comparison

1 January 2027. Engine 0.8.1.

The specification asks for one test above all: take a scene normally, take it a stop under and push the film one stop, and take it a stop under and correct that while printing. With the face printed equally bright, the three must differ in more than brightness.

## Result

They do. Greys through the exact print model, matched at mid grey:

| | Normal | Under, pushed | Under, printed lighter |
|---|---|---|---|
| Print exposure needed | 0 | +0.16 | -0.44 |
| Contrast at mid grey, L* per stop | 15.7 | 18.7 | 15.7 |
| Black, L* of a grey 5 stops under | 7.4 | 6.3 | 10.8 |
| L* of a grey 2 stops over | 83.2 | 88.4 | 83.3 |
| Grain at mid grey, full size, sd of L* | 1.78 | 2.11 | 1.91 |

And a night portrait (`33TJ_20150731`), matched on the face, as shares of paper white:

| | Normal | Under, pushed | Under, printed lighter |
|---|---|---|---|
| Face | 0.495 | 0.495 | 0.495 |
| Shaded side of the face | 0.148 | 0.119 | 0.147 |
| Road | 0.031 | 0.019 | 0.031 |
| Lamp | 0.989 | 0.995 | 0.989 |

Why:

- **Pushing** makes the film curve steeper, so shadows drop, lights rise and the same grain is amplified.
- **Printing lighter** moves along the straight part of the curve, so most tones come out as before. The deepest shadows reach the film's toe, where there is nothing left to print, and the lighter print turns them from black to grey.
- The printed-lighter version is also up to 3 units of a*b* greener and bluer in the lights, as the three layers' curves are not parallel.

`test_grain` now repeats the grey comparison on every run.

## What it uncovered

At first the underexposed film had *less* grain than the normal one (1.62 against 1.76). In the model grain rose steadily with exposure: every developed grain added its full dye, so chance variations only piled up.

The granularity curves in Kodak's data sheet for Vision3 500T 5219 (H-1-5219), the kind of film Night 500T is guided by, show the opposite. Read from the chart, green grain is about 1.5 times as strong 3 stops under as at mid grey, and falls slightly further above it.

The missing part was the dye supply. In each layer the fast grains are large but get little of the chemical that forms dye, so the more of them develop, the less each one shows. The profile now has a `starvation` for the fastest and slowest grains, and dye per grain spans a wider range. Green grain through a 48 um circle, relative to mid grey:

| Stops from mid grey | -5 | -3.3 | -1.5 | 0 | +1.5 | +3 | +5 |
|---|---|---|---|---|---|---|---|
| Before | 0.28 | 0.61 | 0.85 | 1 | 1.11 | 1.20 | 1.30 |
| Now | 0.83 | 1.17 | 1.09 | 1 | 0.94 | 0.90 | 0.87 |

Grain at mid grey in the normal process was kept the same in every layer, and tone curves and colours do not change. Shadows gain a little texture and lights lose a little.

## Speed (engine 0.8.1)

Sharing the supply needs many more small grains, and engine 0.8.0 took almost twice as long for a full-size print. Where a class has more than 500 grains in a 16 x 16 um cell, the engine now draws only a part f of them, each with 1 / sqrt(f) of the dye, and lays the remaining 1 - sqrt(f) of the dye down evenly. The mean and the variance stay exactly the same, and the measured spectrum, the preview match and all grain tests agree with drawing them all. A bright 1400 x 1000 test area went from 48 s to 15 s, against 17 s before the grain change.

## Limits

- Both the push curves and the grain sizes are authored. This shows that the model is consistent and has the right direction, not that a real film behaves by these amounts. The peak in the shadows is milder than Kodak's.
- The supply is shared by exposure alone. A push does not use it up faster.
- Recipes saved earlier print with the new grain and say they came from another version.
