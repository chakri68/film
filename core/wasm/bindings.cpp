// C interface used by the browser worker. Strings returned here stay valid until the next call.
#include <emscripten.h>
#include <emscripten/heap.h>

#include <memory>

#include "darkroom.hpp"
using namespace darkroom;
namespace {
std::unique_ptr<Darkroom> room;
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
    room = std::make_unique<Darkroom>(Engine(loadProfiles(f, true), calibrationFromJson(f.at("print-calibration.json"))));
    return Json{{"ok", true}};
  });
}
EMSCRIPTEN_KEEPALIVE const char* dk_wedge(const char* process) {
  return guarded([&] {
    if (!room) throw std::runtime_error("Profiles are not loaded.");
    return Json{{"ok", true}, {"rows", wedge(room->engine(), process)}};
  });
}
EMSCRIPTEN_KEEPALIVE const char* dk_open(const uint8_t* data, size_t size) {
  return guarded([&] {
    if (!room) throw std::runtime_error("Profiles are not loaded.");
    return room->open(data, size);
  });
}
EMSCRIPTEN_KEEPALIVE const char* dk_open_picture(const uint8_t* rgba, int width, int height) {
  return guarded([&] {
    if (!room) throw std::runtime_error("Profiles are not loaded.");
    return room->openPicture(rgba, width, height);
  });
}
EMSCRIPTEN_KEEPALIVE const char* dk_render(const char* recipe, int longEdge, int draft) {
  return guarded([&] {
    if (!room) throw std::runtime_error("Profiles are not loaded.");
    Json r = room->render(Json::parse(recipe), longEdge, draft != 0);
    r["ok"] = true;
    return r;
  });
}
EMSCRIPTEN_KEEPALIVE const uint8_t* dk_pixels() { return room->pixels().data(); }
EMSCRIPTEN_KEEPALIVE const uint8_t* dk_reference() { return room->decoded().preview.data(); }
EMSCRIPTEN_KEEPALIVE int dk_reference_width() { return room->decoded().previewWidth; }
EMSCRIPTEN_KEEPALIVE int dk_reference_height() { return room->decoded().previewHeight; }
EMSCRIPTEN_KEEPALIVE const char* dk_frame(int width, int height) {
  return guarded([&] {
    if (!room) throw std::runtime_error("Profiles are not loaded.");
    FrameStats s = renderSyntheticFrame(room->engine(), width, height);
    return Json{{"ok", true}, {"seconds", s.seconds}, {"bufferBytes", s.bufferBytes}, {"checksum", s.checksum}};
  });
}
EMSCRIPTEN_KEEPALIVE double dk_heap() { return double(emscripten_get_heap_size()); }
}
