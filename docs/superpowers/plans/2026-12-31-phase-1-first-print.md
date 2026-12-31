# Phase 1 First Print Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Make a 1,024 px print from one RAW file with exposure and print controls, save its recipe and reproduce it exactly.

**Architecture:** `Scene` (decoder output, camera RGB plus clip mask) → sparse highlight extension → layer exposures at 0 EV with scatter → negative (dye amounts) → print (sampled transform built from the spectral print model). `Darkroom` caches each node under a key of only the inputs that affect it.

**Tech Stack:** As Phase 0, plus React.

**Spec:** `film-spec.md` (Revision 2)

## Global Constraints

- Gate 36 × 24 mm, contain fit, never cropped. Radii are in µm on film.
- Fixed tungsten balance by default, as-shot optional. Grey anchor 0.18 at 0 EV.
- Estimated highlights by default, capped at `maxExtensionEV`. Measured adds nothing.
- Filtration, print exposure and display mode never touch the negative. Display mode never changes the print key.
- No grain, noise reduction, push or pull in this phase; say so in the interface.

## Review Focus

- Recipe opened with a different RAW: ask for the right file, never apply silently.
- Recipe made with other profiles: warn and name them.
- Hand-edited recipe with a bad value: error naming the field, current print kept.
- Portrait files: gate turns, print is upright.
- Fast slider dragging: newest value wins, no backlog.

## Tasks

### Task 1: Scene and highlights — `core/src/{decoder,scene}.{hpp,cpp}`
`Decoded decodeRaw(bytes, size, Scene* = nullptr)`; `std::vector<Extension> extendHighlights(const Scene&, double capEV)`
- [x] Constant and linear fields survive demosaicing; clipped synthetic light gains energy only at clipped pixels and stays within the cap; Measured is untouched.

### Task 2: Staged renderer — `core/src/darkroom.{hpp,cpp}`
`Darkroom::open(bytes)`, `Darkroom::render(recipe, longEdge) -> Json`, `pixels()`
- [x] Uniform field stays uniform through scatter; red halo exceeds green exceeds blue; sampled print matches the spectral print within 1.5/255; filtration reuses the negative; equal recipes give equal hashes.

### Task 3: Interface — `web/src/`
- [x] React app: open, light and highlight choice, exposure, print exposure, filtration, display mode, save print, save and open recipe.
- [x] Browser tests in Chrome and Firefox, slider latency measured.

### Task 4: Report — `docs/phase-1-report.md`
