Two candidate retunings of the synthetic film and paper. Natural is in use, in `tools/make_profiles.py`.
Vivid is kept for reference. `search.cpp` found them by
matching the colours of 13 surfaces, with neutral greys and filter headroom enforced; 12 other
surfaces were held back to check them.

The search starts from the values used before the retuning. `search.cpp` needs `-DGMAX` (contrast limit) and `-DLPEN` (penalty for darkening):
natural 2.75 and 0.8, vivid 3.05 and 0.3. Usage: `search SECONDS OUTPUT_DIR`. It uses several threads,
so repeated runs differ slightly.

`daylight.cpp` tunes what Day 160D does not share with Night 500T, with the same surfaces under daylight. It is built with
GMAX 2.75 and LPEN 0.8. Usage: `daylight SECONDS PROFILE_DIR`.
