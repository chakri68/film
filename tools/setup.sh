#!/usr/bin/env bash
# Fetch the pinned toolchain, LibRaw and web packages into this folder. Safe to rerun.
set -euo pipefail
cd "$(dirname "$0")/.."
[ -d third_party/libraw ] || git clone --depth 1 -b 0.22.3 https://github.com/LibRaw/LibRaw.git third_party/libraw
[ -d .toolchain/emsdk ] || git clone --depth 1 https://github.com/emscripten-core/emsdk.git .toolchain/emsdk
.toolchain/emsdk/emsdk install 7.0.5
.toolchain/emsdk/emsdk activate 7.0.5
(cd web && npm ci)
[ -n "${CI:-}" ] || (cd web && npx playwright install firefox)  # the published build runs no browser tests
