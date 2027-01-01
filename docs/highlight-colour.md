# The colour of clipped highlights

1 January 2027. Engine 0.4.0.

## The fault

In a lamplit portrait the glow on the wall turned yellow-green on its way to white. The film was not the cause: a steady warm colour goes orange, yellow, white. The photograph was. Its red stops at the maximum while green keeps rising, so green against red drifts from 0.33 on the plain wall to 0.97 beside the lamp.

The highlight estimate should have restored the red, but took its reference colour from pixels at 250 to 253 of 255, which are already flattened in the same way.

## What changed

- The reference colour comes from values below 0.9 of white, fully trusted below 0.7. Brighter pixels count for more, as they are likelier to belong to the thing that clipped.
- A surviving channel counts by its share of the light. Near a lamp the weak blue is mostly stray light.
- Where every channel is lost and a strong colour would need more than the 3-stop cap, the colour is kept and light is given up.
- In finished pictures the estimate fades in from 240 to 250 of 255. Switching on at clipping left dark specks where compression noise falls just short of it. RAW files still change only at clipped samples.

## Results

- Synthetic warm glow, clipped pixels: green against red is off by 1.17 stops as recorded and 0.38 estimated. The worst pixels, where green is lost too, reach 0.64 for a true 0.33.
- A yellow ball on a red wall stays yellow.
- Synthetic warm lamps recover 19% to 134% of their light (before: 19% to 139%).
- Of 17 test files, prints change visibly in the lamplit portrait and slightly in two neon portraits. The campfire's estimated extra light rises from 9% to 73% of the frame's light, inside flames that already printed white.

## Limits

These are still guesses. A lamp whose colour differs from the surfaces around it takes their colour. Finished pictures whose tone curve flattens below 0.7 of white keep some of the yellow shift.
