# Phase 1 report

31 December 2026. AMD Ryzen 7 5800U, Linux, Chrome 159 and Playwright Firefox 162.0.1.

**Exit condition met.** A real night photograph prints at 1,024 px, its recipe can be saved, and reopening both gives the same print, checked by pixel fingerprint in both browsers. Changing filtration keeps the negative.

## Measurements

| Check | Target | Chrome | Firefox |
| --- | --- | --- | --- |
| Print slider, 95th percentile of 100 edits | 33 ms | 26 ms | 26 ms |
| Exposure slider | 100 ms | 53 ms | 50 ms |
| Settled preview | 500 ms | 53 ms | 51 ms |
| Peak engine memory, 16 MP photo open plus a synthetic 12 MP frame | 1.5 GiB | 758 MiB | 758 MiB |

Times are from request to reply in the page and leave out drawing to the screen. Slider drafts use a coarser print transform. Browser and native prints agree within 1 level of 255.

## Accuracy of the approximations

- **Layer matrix.** Against the spectral film model it is off by 0.22 stops on average (RMS) and 2.1 stops at worst, over synthetic colours under five lights. Strongly saturated colours are the weak case.
- **Sampled print.** 99% of tested colours fall within 1 level of 255 of the spectral model. The worst case is about 2% of white, in a single dark channel of a bright colour.
- **Clipped highlights.** Tested on synthetic lamps of three sizes, clipped at 1 to 7 stops. The estimate recovered between 19% and 139% of the true light, against 5% to 81% as recorded. It overshoots on large lamps clipped by about 3 stops, and stays far too low on very bright ones.

## Judging the look

Ten Pexels night photographs were printed as a visual check: city streets, neon, lamplight and portraits, from several countries and across a range of skin tones. They are finished JPEGs, so they test the look and not RAW accuracy.

They exposed a real fault: yellow and orange light printed pink. The synthetic dyes absorbed too much blue, and the orange mask was a fixed tint. The dyes now include the loss of masking coupler, which fixed it. Reds and pinks still lean slightly towards orange, and saturated neon prints softer than the source.

This was a single visual pass by Claude, not a viewer study. The curves are tuned to neutral greys, not to these photographs.

## Limits

- No grain, noise reduction, push or pull, test strips, undo or full-size export.
- No Pixel 8 file has been tested. The Pixel files are from the 2016 model.
- Dye, paper, scatter and curve data are synthetic. Nothing here claims to match a real film.
- Highlight estimates are guesses and are labelled so in the interface.
- Finished pictures are converted to 8-bit sRGB by the browser before printing.
