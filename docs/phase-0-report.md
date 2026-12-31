# Phase 0 report

31 December 2026. AMD Ryzen 7 5800U, 14 GB RAM, Linux, Chrome 159, Playwright Firefox 162.0.1.

**Decision: continue with the browser as the main route.** Decoding works and memory is well inside the budget. A real Pixel 8 DNG has not been tested yet.

## Measurements

| Check | Result |
| --- | --- |
| RAW decode in Chrome, four 12–16 MP files | 1.1–1.8 s, engine memory 59–72 MiB |
| Synthetic 4080 × 3072 frame in Chrome, three in a row | 19.9, 17.8 and 17.9 s, peak engine memory 547 MiB, identical output |
| Same frame, native, one thread | 16.5 and 19.6 s in two runs, 530 MiB |
| Same checks in Firefox | Decode 0.8–2.0 s; frames 21.0, 18.9 and 19.1 s; peak 547 MiB |
| Engine download | 832 KB WebAssembly, uncompressed |

The synthetic frame does the full spectral negative-to-print calculation for every pixel and holds the full-size buffers planned for the real renderer. It has **no scatter, grain or real image input**, so it is a lower bound on time, not a Reference export estimate.

## What was tested

- Six profile files plus the CIE observer and D50 tables. Validation rejects missing provenance, wrong wavelength grids and invalid values, and names the field.
- The −8 to +8 stop wedge, density slabs, print baseline, print exposure direction and both display modes. The printed wedge stays neutral within 2% of display range from −2 to +2 stops.
- Browser and native output agree: wedge values within 1e-9, manifests equal for the fields compared.
- Truncated, empty and non-RAW files give an error and leave the engine working. The app decodes with the network off and makes no outside requests.

## Fixtures

| File | Camera | Notes |
| --- | --- | --- |
| `…220618_556-merged.dng` | Pixel (2016), HDR+ merged | Night campfire, about 2,850 K. 0.7–1.9% of samples clipped, by channel |
| `…203435_899-merged.dng` | Pixel (2016), HDR+ merged | Campsite at dusk |
| `…115157_431-frame0.dng` | Pixel (2016), single frame | Portrait orientation |
| `nasa-iss042e297200.NEF` | Nikon D4 | Conventional Bayer file |

The DNGs are from Google's HDR+ burst dataset and the NEF is from the rawpy test files. They are downloaded, not redistributed. Check their licences before publishing any.

## What the files taught us

- **Gain maps are required** in the merged Pixel files. The engine now applies them. Skipping them darkens the corners.
- LibRaw rounds fractional black levels down (63.75 becomes 63) and does not flag the DNG colour matrices. The engine uses the exact values and does its own DNG colour conversion.
- Colour paper must be much faster in blue and green than in red. Without that, the print baseline needs impossible negative filtration.
- Removing the paper black's own colour tinted mid-grey, so black is now removed by luminance. The specification has been updated.

## Limits

- All film, paper and process curves are synthetic. The film layer contrasts and paper shoulders were tuned to look neutral.
- The preview is a reduced image for inspection. There is no full-resolution demosaicing yet.
- Highlight estimation, noise profiles and lens corrections are not implemented. Other DNG corrections are reported as pending, and required ones block rendering.
- Linear DNG support is written but untested, because no sample was available.
- For non-DNG files the white level is LibRaw's figure, so clipping counts may be low.
