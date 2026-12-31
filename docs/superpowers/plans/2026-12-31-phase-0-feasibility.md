# Phase 0 Feasibility Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:executing-plans to implement this plan task-by-task.

**Goal:** Prove the RAW decode path, profile format and memory budget in native code and a browser worker before any UI is built.

**Architecture:** One C++20 core with no UI or decoder dependency, plus a separate LibRaw decoder. Both compile to a native CLI/test binary and to single-threaded WebAssembly run in a Web Worker. Profiles are JSON; the engine derives the print calibration.

**Tech Stack:** C++20, CMake, Emscripten, LibRaw 0.22.3, nlohmann/json 3.11.3, TypeScript, Vite, Playwright.

**Spec:** `film-spec.md` (Revision 2)

## Global Constraints

- Wavelength grid 380–780 nm at 5 nm (81 samples). Densities are base 10.
- 18% grey at zero relative stops. Print exposure and CMY are offsets from the print calibration.
- Every number in a profile has a provenance class: measured, digitised, fitted, assumed or artistic.
- No silent decoder corrections. Unsupported *required* DNG operations are refused.
- No pixel data, filenames or EXIF leave the device. Peak engine allocation under 1.5 GiB.
- React and polished UI wait for Phase 1.

## Review Focus

- Truncated RAW file: clear error, no crash, worker still usable.
- A JPEG or text file renamed to .dng: clear error.
- DNG with a gain map: listed as pending, never described as applied.
- Portrait orientation: manifest dimensions and preview both rotated once.
- A profile edited without updating provenance: validation names the exact field.

## Tasks

### Task 1: Profiles
**Files:** `tools/make_profiles.py`, `profiles/*.json`, `core/src/profiles.{hpp,cpp}`
**Produces:** `ProfileSet loadProfiles(json files)`, `std::vector<std::string> validateProfiles(files)`
- [x] Tests: shipped set validates; a missing provenance entry, wrong grid, nonfinite value and unknown class each fail and name the field.
- [x] Implement, run `ctest`.

### Task 2: Wedge, calibration and display
**Files:** `core/src/engine.{hpp,cpp}`
**Produces:** `Vec3 developNegative(spectrum, ev, process)`, `Vec3 printXYZ(dyes, evOffset, cmyOffset)`, `Calibration calibrate(profiles)`, `Rgb display(xyz, mode)`
- [x] Tests: density 1 → 0.1 and 2 → 0.01 within 1e-5; exposure doubles per stop; negative density nondecreasing over −8…+8 in half stops and strict inside the usable range; positive order kept with ties allowed; grey at zero offsets reflects 18% of paper white and is neutral; more print exposure darkens; pushing leaves calibration unchanged; display optimised maps paper white/black to 1/0.
- [x] Implement, run `ctest`, then write `print-calibration.json` from the CLI.

### Task 3: RAW decoding
**Files:** `core/src/decoder.{hpp,cpp}`, `core/cli/main.cpp`
**Produces:** `Decoded decodeRaw(bytes)` with a JSON manifest (layout, CFA, black/white, neutral, matrices, opcodes, correction owners, warnings, clipping) and a small neutral preview.
- [x] Tests on real fixtures and on truncated, non-RAW and rotated inputs.

### Task 4: Browser worker
**Files:** `core/wasm/bindings.cpp`, `web/`
- [x] Worker messages: `wedge`, `decode`; heap size reported with each reply.
- [x] Browser tests: wedge matches native output, every fixture decodes identically, errors leave the worker usable, page makes no external request, peak heap under budget.

### Task 5: Feasibility report
**Files:** `docs/phase-0-report.md`
- [x] Record measurements, what failed and the decision on the browser route.
