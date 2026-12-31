#pragma once
#include <cstdint>
#include <nlohmann/json.hpp>
#include <vector>

namespace darkroom {
struct Decoded {
  // ok, error, camera, layout, sizes, levels, balance, matrices, opcodes, corrections,
  // warnings, blockers, renderable, clipping
  nlohmann::json manifest;
  // Neutral inspection preview, sRGB 8-bit RGBA, already oriented. Empty on failure.
  std::vector<uint8_t> preview;
  int previewWidth = 0, previewHeight = 0;
};
// Never throws for bad input: manifest.ok is false and manifest.error explains why.
Decoded decodeRaw(const uint8_t* data, size_t size);
// DNG opcode list as [{id, name, optional, bytes, offset}]. Throws on malformed data.
nlohmann::json parseOpcodes(const uint8_t* data, size_t size);
}  // namespace darkroom
