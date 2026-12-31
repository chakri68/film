# Phase 2b, part 1: spectral light

1 January 2027.

Each pixel's light now reaches the film as a guessed spectrum instead of through a fitted matrix. The guess is the balance light times a smooth curve that gives exactly the camera's three values. It only depends on hue, so it is worked out once in a table and the live preview uses it too.

## Is the guess better?

Average difference between the print from the true spectrum and the print from three values (ΔE, 1976). Lower is better. None of these lights was used to set the model up.

| Light | Matrix (before) | Spectral (now) |
| --- | --- | --- |
| Surfaces and skin under four lights | 4.1 | 3.8 |
| Single-colour LEDs | 16.4 | 12.3 |
| Two LEDs mixed | 11.1 | 12.4 |
| Neon, sodium, mercury, argon | 16.2 | 14.7 |
| White LEDs and fluorescent tubes | 9.1 | 7.9 |

A small gain, not a breakthrough. Three numbers cannot tell a sodium lamp from an amber LED, and no method can recover that. A first trial suggested a much larger gain for LEDs, but its test lights had the same shape as the guess.

Purples need two separate lights, which one smooth curve cannot imitate, so there the matrix is still used.

On photographs the change is subtle: amber light and fire are slightly richer and less green. Neon is nearly unchanged. No artefacts were seen in noisy shadows.

## Why reds lean orange and colours are soft

Not because of light conversion. Given the exact spectrum, the synthetic film and paper still do it:

| Surface | Hue, plain digital | Hue, film | Colour strength, digital | film |
| --- | --- | --- | --- | --- |
| Deep red | 29° | 36° | 72 | 61 |
| Pink | 14° | 21° | 29 | 17 |
| Light skin | 40° | 43° | 30 | 21 |
| Dark skin | 45° | 46° | 19 | 17 |
| Green | 148° | 159° | 66 | 39 |
| Blue | −74° | −86° | 56 | 31 |

## The retuning

The stock and paper were then retuned ("natural", chosen by the user from three versions) on 13 surfaces. These 12 others were held back. Colour strength:

| Surface | True | Before | Now |
| --- | --- | --- | --- |
| Light skin | 27 | 19 | 20 |
| Brown skin | 23 | 20 | 22 |
| Very deep skin | 14 | 13 | 14 |
| Brick | 35 | 29 | 32 |
| Lemon | 61 | 34 | 43 |
| Navy | 36 | 18 | 22 |

Skin hues are within about 1° of true, from 2° to 4° too orange. Greys stay neutral. The user could not tell the three versions apart in photographs, so the effect is small in practice.

The cost is that a more colourful film exaggerates errors in the guessed light. The print errors in the first table become 5.8, 16.5, 10.2, 19.5 and 12.5. The test limits were raised to match. Pastels are still soft, deep red leans 6° towards orange, and purple leans pink. The first two tables describe the film before the retuning.
