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
# The notices that the licences of the code in the published app ask for.
em=.toolchain/emsdk/upstream/emscripten
{
  echo "Darkroom contains the open-source software below. Its own source code is at https://github.com/chakri68/film"
  part() { printf '\n\n======== %s ========\n\n' "$1"; shift; cat "$@"; }
  part "LibRaw 0.22.3, https://github.com/LibRaw/LibRaw, used unchanged under the LGPL 2.1" third_party/libraw/COPYRIGHT third_party/libraw/LICENSE.LGPL
  part "JSON for Modern C++ 3.11.3, https://github.com/nlohmann/json" third_party/nlohmann/LICENSE.MIT
  part "React" web/node_modules/react/LICENSE
  part "Emscripten" $em/LICENSE
  part "musl libc" $em/system/lib/libc/musl/COPYRIGHT
} > web/public/wasm/licences.txt
ls -l web/public/wasm
