#!/usr/bin/env bash
# Build the WebAssembly engine and copy it, with the profiles, into the web app.
set -euo pipefail
cd "$(dirname "$0")/.."
source .toolchain/emsdk/emsdk_env.sh >/dev/null 2>&1
emcmake cmake -S . -B build-wasm -G Ninja >/dev/null
cmake --build build-wasm -j8
mkdir -p web/public/wasm
cp build-wasm/core/darkroom.{mjs,wasm} web/public/wasm/
python3 - <<'P'
import json, pathlib
files = {p.name: json.loads(p.read_text()) for p in sorted(pathlib.Path("profiles").glob("*.json"))}
pathlib.Path("web/public/wasm/profiles.json").write_text(json.dumps(files))
P
ls -l web/public/wasm
