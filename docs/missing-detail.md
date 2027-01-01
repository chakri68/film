# Marking missing detail

2 January 2027.

**Mark missing detail**, in the Expose section, colours the parts of the print where nothing can be told apart, in three kinds:

| Mark | Meaning | Can it come back? |
|---|---|---|
| Pink with white stripes | The camera's sensor was full, in at least one colour | No. "Estimate" guesses how bright it was, not what was there |
| Blue | White in this print, though the camera recorded it | Often, with less film exposure or more print exposure |
| Amber | Black in this print | Often, with more film exposure or less print exposure |

- The first kind comes first: a lamp that the camera lost is never called a printing problem, even where it also prints white. It does not change with any setting.
- White and black mean within about 1% of the lightest and darkest the paper can show (252 and 3 of 255 on the screen view, all three colours). They are judged without grain and in the same way for both "Show as" settings.
- A small preview pixel counts as lost by the camera when a quarter of the camera's pixels behind it were.
- Marks follow the settings once a control rests, and are hidden while it moves. They lie above the print, so saved pictures never contain them.
- `darkroom marks PROFILES PHOTO RECIPE LONG_EDGE` gives the shares on the command line.

Limits: a strong colour can lose detail in one or two paper layers and still not be marked. Blue and amber areas may also rest on the ends of the film curve, and then print exposure alone does not help; the inspector shows which. In finished pictures, such as JPEGs, what the phone or editor made white or black cannot all be told from the scene.
