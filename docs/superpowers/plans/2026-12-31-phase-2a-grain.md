# Phase 2a Grain Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Stochastic film grain with push and pull, seen in a 1:1 close-up and a full-size export, in the browser and natively.

**Architecture:** `GrainModel` is fitted to the characteristic curves when the engine loads. A reference job holds scattered light at output size, then renders independent tiles: grains placed in film coordinates → dye on sub-pixel cells → enlarger blur → sampled print → average in linear light.

**Tech Stack:** As Phase 1.

**Spec:** `film-spec.md` (Revision 2), stages 4 and 5, Experiment 3. Spectral exposure, direct spectral printing and the inspector are left for Phase 2b.

## Decisions

- Activation needs `hits` absorbed quanta (4), not the toy 1 − exp(−kH): a single-hit law cannot follow the toe of the curves.
- Classes of grain share a sensitivity, size and dye mass. Fast grains are larger. Class amounts come from a bounded fit, nested so pull ≤ normal ≤ push, which makes every normally developed grain stay developed when pushed.
- Synthetic push and pull curves now share the normal shoulder position, because development cannot change what was exposed.
- Within a 16 µm film cell, grains of a class arrive in order of activation threshold. Only grains that activate are generated, and more exposure only adds grains.
- Dye is integrated exactly over each cell, so sample count only affects the print nonlinearity.
- The live preview stays grain-free and says so. Fast grain is Phase 3.
- Added while building: up to eight helper workers in the browser, each given only a patch of light. Close-ups cover about 4 mm of film whatever the size of the photograph.

## Global Constraints

- Grain depends only on seed, film position, layer, exposure and process. Never on tile, output size or print settings.
- Print calibration stays fixed under push and pull.
- Peak engine memory under 1.5 GiB. A 512 × 512 crop under 30 s in the browser. Cancel within 1 s.

## Review Focus

- A setting changes during a long export: the export stops, no stale picture is offered.
- Recipe saved before grain existed: opens with the default seed.
- Close-up at the frame edge or of a picture smaller than 512 px: stays inside the frame.
- Another photo opened during an export: export stops first.
- Very bright or very dark areas: no dye outside its range, no runaway time.

## Tasks

- [x] 1. `core/src/grain.{hpp,cpp}`: fit, generator, tests for mean, variance, covariance, repeats, push superset.
- [x] 2. `Darkroom::beginReference/renderTile`: whole against tiles, sample convergence, seed and hash rules.
- [x] 3. Command line `reference` with threads. Convergence report. Tune by eye.
- [x] 4. Browser: development choice, close-up, full-size PNG with progress and cancel, tests, timings.
- [x] 5. Report, README, spec note.
