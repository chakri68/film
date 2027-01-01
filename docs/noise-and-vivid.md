# Camera noise and the vivid film

1 January 2027. Engine 0.6.0.

## Camera noise

Dark parts of night RAW files printed with black dots and yellow flecks. That was not film grain. Chance variation in the sensor put some values at or below zero, and the blue channel, the noisiest, tinted skin. In a night view of Zurich 15% of preview pixels held no light at all.

DNG files state how much their sensor varies. **Camera noise: Reduce**, the default for such files, now uses that before the light reaches the film:

- Within 11 × 11 pixels it compares the variation there is with the variation noise explains. Brightness keeps the excess, and each colour follows brightness unless it has detail of its own.
- A fifth of the noise in brightness always stays, so flat areas do not look like plastic.
- Lens shading correction, which amplifies noise in the corners, is allowed for. Clipped samples are not touched.
- It takes about half a second to one second, once for each photo.

Checks: on a synthetic sensor, flat areas lose at least 65% of their error in every channel, averages do not move, and stripes two pixels wide and hard edges get no worse. **As recorded** gives the same print as a file with no noise data.

Limits: very faint texture, weaker than the noise, goes with it. Soft blotches wider than the window stay. NEF files and finished pictures carry no such data and are left alone. Recipes from before print without it. At full size one night portrait was compared by eye: skin is clean, with eyes, lips and leather as sharp as before, and dark hair slightly softer.

## Vivid

The film makes bright, strong colours pale: a red flag in the Pixel 8 Pro photo falls from a colour strength of 63 to 31. **Colour: Vivid** is a second variant of the same stock in which a layer exposed more than the others holds them back, by 20% of the difference in log exposure. Greys, tone and grain stay those of the stock.

The idea comes from interlayer effects in real colour film. The strength was chosen by eye on 18 photographs, so it is classed as artistic. It makes reds, blues and neon stronger and lamplit skin more orange, so **Natural** stays the default. It only partly restores very bright colours.

## Speed and memory

On battery, old and new versions measured in turn in Firefox gave the same slider times (print 34 against 35 ms, exposure 91 against 95 ms, 95th percentile, first round). Both slowed together in the second round as the processor slowed. The print slider target of 33 ms is therefore narrowly missed on battery in Firefox. Peak engine memory in the 12 MP test rose from 702 to 775 MiB, for the second copy of the picture.
