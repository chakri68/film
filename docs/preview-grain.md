# Grain in the live preview

At 1,024 px a preview pixel covers about 35 µm of film, far more than a grain, so only the sum over many grains matters. The preview adds random variation whose strength comes from the same grain model as the close-ups, for each layer, exposure and process. No strength is tuned by eye, and grain is not enlarged to make it visible. The pattern depends only on the seed and preview size, so it stays still while settings change.

Checked on even greys against drawn grains at the same pixel size (`test_grain`), in 8-bit levels:

| Grey, process | Mean, preview / drawn (green) | Variation, preview / drawn (red, green, blue) |
| --- | --- | --- |
| 2%, normal | 31.3 / 31.3 | 0.75 0.55 0.63 / 0.78 0.56 0.65 |
| 18%, normal | 116.5 / 116.8 | 2.40 1.80 2.19 / 2.54 1.94 2.33 |
| 18%, push 1 | 187.0 / 187.3 | 3.22 2.38 2.70 / 3.39 2.49 2.86 |
| 70%, normal | 204.4 / 204.4 | 2.98 2.18 2.48 / 3.04 2.24 2.55 |

The preview is up to 7% weaker. It is a different random pattern from the close-up, with the same statistics, and it does not show single grains.
