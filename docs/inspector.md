# Inspector

1 January 2027. Phase 2. The print itself is unchanged, so the engine version stays at 0.4.0.

**Inspect a spot** follows one place in the print through the whole process: light on the film, dye in the negative, light on the paper, dye in the print. Both characteristic curves show where the three layers sit, and a sentence says what that means. A list names what is approximate for this photograph and these settings, including the grain pattern in use.

- A spot is 5 × 5 pixels of the 1,024 px preview, averaged as light. Grain is left out, so the reading does not flicker.
- Light is in stops from mid grey: 18% grey for the film, and for the paper what that grey gives in a standard print.
- The exact spectral print model is used, not the sampled table the preview uses.
- "Clipped" is the share of the spot's pixels with at least one clipped channel in the photograph.

Checks: on 24 flat patches, two processes and both display modes, the reading is within 1 of 255 of the print made without grain, and inspecting never changes the print. Mid grey reads 0 stops in every layer and 18% of paper white. Browser tests cover pointing, dragging, arrow keys, settings and leaving.

Limits: it reads the current print only, not a kept one. In a detailed or very grainy spot the averaged reading differs a little from any single pixel.
