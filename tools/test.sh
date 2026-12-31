#!/usr/bin/env bash
# Native tests, then browser tests. The full-frame test runs last, alone, so its timing is fair.
set -euo pipefail
cd "$(dirname "$0")/.."
cmake -S . -B build-native -G Ninja >/dev/null
cmake --build build-native -j8
build-native/core/test_core profiles & a=$!
build-native/core/test_decoder fixtures/raw & b=$!
wait $a; wait $b
tools/build_wasm.sh
cd web
npm run build
npx playwright test --grep-invert "full frames"
npx playwright test --grep "full frames" --workers 1
