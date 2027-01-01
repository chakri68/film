# Day 160D

2 January 2027.

The second film, for sunlight and flash, as the specification's darkroom release asks. Like Night 500T it is an original synthetic film. Its name is a design target and not a certified speed.

| | Night 500T | Day 160D |
|---|---|---|
| Light it is made for | 3200 K | 5500 K |
| Contrast of the film (gamma) | 0.55 | 0.60 |
| Grain: size, dye per grain | 1, 1 | 0.85, 0.45 |
| Share of light in the glow (red layer) | 3.5% | 1.5% |

The dyes, orange mask, enlarger and paper are the same. Each film has its own print calibration, and a recipe names it.

- **Light** now offers "As the film sees it" and "Match camera". The first keeps the colour of the light, so lamps are golden on Day 160D and daylight is blue on Night 500T.
- When a RAW file says the camera saw light the film is not made for, a note under the film says so. Nothing is switched by itself, and new photos still start on Night 500T.
- Prints on Night 500T are the same as before to the last pixel, so the engine version stays 0.8.1.

Colour: sensitivities and layer contrasts were tuned with `tools/colour-retune/daylight.cpp` on 13 surfaces in daylight and checked on 12 others. The score went from 5.60 to 4.89, and on the others from 3.84 to 3.73 (Night 500T in its own light: 5.70 and 3.99; lower is better). All seven skin tones keep their hue to within about one degree, and greys stay within 1.4 units of neutral.

Limits: everything is authored, not measured. Strong colours print weaker than in life, as on Night 500T. The speed only shows in the grain, because exposure is set relative to a metered mid grey.
