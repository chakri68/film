// C interface used by the browser worker. Strings returned here stay valid until the next call.
#include <emscripten.h>
#include <emscripten/heap.h>

#include <memory>

#include "darkroom.hpp"
using namespace darkroom;
namespace {
std::unique_ptr<Darkroom> room;
std::string text;
TilePatch patch;
TileImage tile;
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
EMSCRIPTEN_KEEPALIVE const char* dk_open_picture(const uint8_t* rgba, int width, int height, int wide, const float* gain, int gainWidth, int gainHeight, float offsetPlain, float offsetHdr) {
  return guarded([&] {
    if (!room) throw std::runtime_error("Profiles are not loaded.");
    GainMap map{gainWidth, gainHeight, {}, offsetPlain, offsetHdr};
    map.stops.assign(gain, gain + size_t(gainWidth) * gainHeight);
    return room->openPicture(rgba, width, height, wide ? Primaries::DisplayP3 : Primaries::Srgb, std::move(map));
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
EMSCRIPTEN_KEEPALIVE const char* dk_light_table(const char* recipe, int longEdge) {
  return guarded([&] {
    if (!room) throw std::runtime_error("Profiles are not loaded.");
    Json r = room->lightTable(Json::parse(recipe), longEdge);
    r["ok"] = true;
    return r;
  });
}
EMSCRIPTEN_KEEPALIVE const uint8_t* dk_table_pixels() { return room ? room->tablePixels().data() : nullptr; }
EMSCRIPTEN_KEEPALIVE const char* dk_marks(const char* recipe, int longEdge) {
  return guarded([&] {
    if (!room) throw std::runtime_error("Profiles are not loaded.");
    Json r = room->marks(Json::parse(recipe), longEdge);
    r["ok"] = true;
    return r;
  });
}
EMSCRIPTEN_KEEPALIVE const uint8_t* dk_mark_pixels() { return room ? room->markPixels().data() : nullptr; }
EMSCRIPTEN_KEEPALIVE const char* dk_inspect(const char* recipe, int longEdge, double x, double y) {
  return guarded([&] {
    if (!room) throw std::runtime_error("Profiles are not loaded.");
    Json r = room->inspect(Json::parse(recipe), longEdge, x, y);
    r["ok"] = true;
    return r;
  });
}
// One engine holds the photograph and hands out patches of light; helpers turn them into tiles.
EMSCRIPTEN_KEEPALIVE const char* dk_job_begin(const char* recipe, int longEdge, int x, int y, int width, int height, int samples, int negative) {
  return guarded([&] {
    if (!room) throw std::runtime_error("Profiles are not loaded.");
    ReferenceOptions options;
    options.samples = samples, options.keepPixels = false, options.negative = negative != 0;
    Json r = room->beginReference(Json::parse(recipe), longEdge, {x, y, width, height}, options);
    r["ok"] = true;
    return r;
  });
}
EMSCRIPTEN_KEEPALIVE const char* dk_job_patch(int index) {
  return guarded([&] {
    patch = room->referencePatch(index);
    const Region &t = patch.tile, &l = patch.light;
    return Json{{"ok", true}, {"tile", {t.x, t.y, t.width, t.height}}, {"light", {l.x, l.y, l.width, l.height}}};
  });
}
EMSCRIPTEN_KEEPALIVE const float* dk_job_patch_data() { return patch.logH.data(); }
EMSCRIPTEN_KEEPALIVE void dk_job_end() { room->endReference(); }
EMSCRIPTEN_KEEPALIVE const char* dk_helper_begin(const char* recipe, int width, int height, int lightWidth, int lightHeight, int samples, int sixteen, int negative) {
  return guarded([&] {
    if (!room) throw std::runtime_error("Profiles are not loaded.");
    ReferenceOptions options;
    options.samples = samples, options.sixteen = sixteen != 0, options.negative = negative != 0;
    room->beginPatches(Json::parse(recipe), width, height, lightWidth, lightHeight, options);
    return Json{{"ok", true}};
  });
}
EMSCRIPTEN_KEEPALIVE const char* dk_helper_tile(int x, int y, int width, int height, int lx, int ly, int lwidth, int lheight, const float* logH) {
  return guarded([&] {
    tile = room->renderPatch({{x, y, width, height}, {lx, ly, lwidth, lheight}, {logH, logH + size_t(3) * lwidth * lheight}});
    return Json{{"ok", true}};
  });
}
EMSCRIPTEN_KEEPALIVE const uint8_t* dk_helper_pixels() { return tile.pixels.data(); }
EMSCRIPTEN_KEEPALIVE const uint16_t* dk_helper_deep() { return tile.deep.data(); }
EMSCRIPTEN_KEEPALIVE const uint8_t* dk_pixels() { return room->pixels().data(); }
EMSCRIPTEN_KEEPALIVE const uint8_t* dk_reference() { return room->decoded().preview.data(); }
EMSCRIPTEN_KEEPALIVE int dk_reference_width() { return room->decoded().previewWidth; }
EMSCRIPTEN_KEEPALIVE int dk_reference_height() { return room->decoded().previewHeight; }
EMSCRIPTEN_KEEPALIVE double dk_heap() { return double(emscripten_get_heap_size()); }
}
