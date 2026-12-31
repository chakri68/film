#!/usr/bin/env bash
# Native tests, then browser tests. Timing tests run last and alone, so they are fair.
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B build-native -G Ninja >/dev/null
cmake --build build-native -j8
build-native/core/test_light profiles & d=$!
build-native/core/test_core profiles & a=$!
build-native/core/test_decoder fixtures/raw & b=$!
build-native/core/test_darkroom profiles fixtures/raw & c=$!
wait $a; wait $b; wait $c; wait $d
build-native/core/test_grain profiles  # uses every core
tools/build_wasm.sh
cd web
npm run build
npx playwright test --grep-invert "timing:"
npx playwright test --grep "timing:" --workers 1
