// C interface used by the browser worker. Strings returned here stay valid until the next call.
#include <emscripten.h>
#include <emscripten/heap.h>

#include <memory>

#include "decoder.hpp"
#include "engine.hpp"
using namespace darkroom;
namespace {
std::unique_ptr<Engine> engine;
Decoded decoded;
std::string text;
template <class F>
const char* guarded(F f) {
  try {
    text = f().dump();
  } catch (const std::exception& e) {
    text = Json{{"ok", false}, {"error", e.what()}}.dump();
  }
  return text.c_str();
}
}  // namespace
extern "C" {
EMSCRIPTEN_KEEPALIVE const char* dk_load_profiles(const char* json) {
  return guarded([&] {
    Files f = Json::parse(json).get<Files>();
    engine = std::make_unique<Engine>(loadProfiles(f, true), calibrationFromJson(f.at("print-calibration.json")));
    return Json{{"ok", true}};
  });
}
EMSCRIPTEN_KEEPALIVE const char* dk_wedge(const char* process) {
  return guarded([&] {
    if (!engine) throw std::runtime_error("Profiles are not loaded.");
    return Json{{"ok", true}, {"rows", wedge(*engine, process)}};
  });
}
EMSCRIPTEN_KEEPALIVE const char* dk_decode(const uint8_t* data, size_t size) {
  return guarded([&] {
    decoded = decodeRaw(data, size);
    return decoded.manifest;
  });
}
EMSCRIPTEN_KEEPALIVE const uint8_t* dk_preview() { return decoded.preview.data(); }
EMSCRIPTEN_KEEPALIVE int dk_preview_width() { return decoded.previewWidth; }
EMSCRIPTEN_KEEPALIVE int dk_preview_height() { return decoded.previewHeight; }
EMSCRIPTEN_KEEPALIVE const char* dk_frame(int width, int height) {
  return guarded([&] {
    if (!engine) throw std::runtime_error("Profiles are not loaded.");
    FrameStats s = renderSyntheticFrame(*engine, width, height);
    return Json{{"ok", true}, {"seconds", s.seconds}, {"bufferBytes", s.bufferBytes}, {"checksum", s.checksum}};
  });
}
EMSCRIPTEN_KEEPALIVE double dk_heap() { return double(emscripten_get_heap_size()); }
}
