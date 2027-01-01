#include "darkroom.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace darkroom {
namespace {
double number(const Json& j, const char* section, const char* key, double lo, double hi) {
  const std::string where = section[0] ? std::string(section) + "." + key : key;
  const Json& from = section[0] ? j.value(section, Json::object()) : j;
  if (!from.contains(key) || !from[key].is_number()) throw std::runtime_error("Recipe field " + where + " must be a number.");
  double v = from[key];
  if (!std::isfinite(v) || v < lo || v > hi)
    throw std::runtime_error("Recipe field " + where + " must be between " + Json(lo).dump() + " and " + Json(hi).dump() + ".");
  return v;
}
std::string choice(const Json& j, const char* section, const char* key, std::initializer_list<const char*> allowed) {
  const std::string where = section[0] ? std::string(section) + "." + key : key;
  const Json from = section[0] ? j.value(section, Json::object()) : j;
  std::string got = from.contains(key) && from[key].is_string() ? from[key].get<std::string>() : "", list;
  for (const char* a : allowed) {
    if (got == a) return got;
    list += (list.empty() ? "" : " or ") + std::string(a);
  }
  throw std::runtime_error("Recipe field " + where + " must be " + list + ".");
}
void blur(std::vector<float>& plane, int w, int h, double sigma) {  // Gaussian, mirrored edges
  if (sigma < 0.2) return;
  const int r = std::min(int(std::ceil(3.5 * sigma)), std::max(1, std::min(w, h) - 1));
  std::vector<float> k(r + 1);
  double sum = 0;
  for (int i = 0; i <= r; ++i) sum += (i ? 2 : 1) * std::exp(-0.5 * i * i / (sigma * sigma));
  for (int i = 0; i <= r; ++i) k[i] = float(std::exp(-0.5 * i * i / (sigma * sigma)) / sum);
  std::vector<float> line(size_t(w) + 2 * r), out(plane.size(), 0.f);
  for (int y = 0; y < h; ++y) {
    float* p = &plane[size_t(y) * w];
    for (int x = -r; x < w + r; ++x) line[x + r] = p[x < 0 ? -x : x >= w ? 2 * w - 2 - x : x];
    for (int x = 0; x < w; ++x) {
      const float* c = &line[x + r];
      float v = k[0] * c[0];
      for (int i = 1; i <= r; ++i) v += k[i] * (c[-i] + c[i]);
      p[x] = v;
    }
  }
  for (int y = 0; y < h; ++y)
    for (int i = -r; i <= r; ++i) {
      int yy = y + i;
      yy = yy < 0 ? -yy : yy >= h ? 2 * h - 2 - yy : yy;
      const float *from = &plane[size_t(yy) * w], g = k[std::abs(i)];
      float* to = &out[size_t(y) * w];
      for (int x = 0; x < w; ++x) to[x] += g * from[x];
    }
  plane.swap(out);
}
}  // namespace

std::string fingerprint(const void* data, size_t bytes) {
  const auto* p = static_cast<const unsigned char*>(data);
  uint64_t h = 14695981039346656037ull;
  for (; bytes >= 8; p += 8, bytes -= 8) {
    uint64_t v;
    std::memcpy(&v, p, 8);
    h = (h ^ v) * 1099511628211ull;
    h ^= h >> 32;
  }
  for (; bytes; ++p, --bytes) h = (h ^ *p) * 1099511628211ull;
  char s[17];
  std::snprintf(s, sizeof s, "%016llx", static_cast<unsigned long long>(h));
  return s;
}

Recipe parseRecipe(const Json& j) {
  if (!j.is_object()) throw std::runtime_error("This is not a darkroom recipe.");
  number(j, "", "schemaVersion", 1, 1);
  choice(j, "", "fit", {"contain"});
  choice(j, "print", "paper", {"colour-paper@1"});
  choice(j, "print", "enlarger", {"enlarger@1"});
  choice(j, "print", "view", {"D50"});
  Recipe r;
  r.stock = choice(j, "", "stock", {"night-500t@1", "night-500t-vivid@1", "day-160d@1", "day-160d-vivid@1"});
  r.film = r.stock.rfind(kDay, 0) == 0 ? kDay : kNight;
  r.vivid = r.stock.find("-vivid@") != std::string::npos;
  choice(j, "print", "calibration", {r.film == kDay ? "print-calibration-day-160d@1" : "print-calibration@1"});
  r.asShot = choice(j, "source", "balance", {r.film == kDay ? "daylight" : "tungsten", "as-shot"}) == "as-shot";
  r.estimated = choice(j, "reconstruction", "highlights", {"estimated", "measured"}) == "estimated";
  if (j["reconstruction"].contains("noise")) r.quiet = choice(j, "reconstruction", "noise", {"estimated", "measured"}) == "estimated";
  r.maxExtensionEV = number(j, "reconstruction", "maxExtensionEV", 0, 6);
  r.exposureEV = number(j, "", "exposureEV", -5, 5);
  r.process = choice(j, "", "process", {"normal", "push-one", "pull-one"});
  if (j.contains("seed")) {
    const double seed = number(j, "", "seed", 0, 4294967295.0);
    if (seed != std::floor(seed)) throw std::runtime_error("Recipe field seed must be a whole number.");
    r.seed = uint32_t(seed);
  }
  r.printEV = number(j, "print", "exposureEV", -3, 3);
  const Json cmy = j["print"].value("filterCMY", Json());
  if (!cmy.is_array() || cmy.size() != 3) throw std::runtime_error("Recipe field print.filterCMY must hold three numbers.");
  for (int i = 0; i < 3; ++i) {
    if (!cmy[i].is_number() || !(std::abs(cmy[i].get<double>()) <= 1))
      throw std::runtime_error("Recipe field print.filterCMY must hold numbers between -1 and 1.");
    r.cmy[i] = cmy[i];
  }
  r.display = choice(j, "render", "display", {"display-optimised", "print-proof"}) == "print-proof" ? Display::Proof : Display::Optimised;
  return r;
}

namespace {
Engine engineFor(const Files& f, const std::string& stock) { return Engine(loadProfiles(f, true, stock), calibrationFromJson(f.at(calibrationFile(stock)))); }
}  // namespace
Darkroom::Darkroom(const Files& profiles) : Darkroom(engineFor(profiles, kNight)) {
  waiting_[kDay] = [profiles] { return engineFor(profiles, kDay); };
}
Darkroom::Film& Darkroom::filmOf(const Recipe& r) {
  auto& film = films_[r.film];
  if (!film) {
    if (!waiting_.count(r.film)) throw std::runtime_error("This film is not loaded.");
    film = std::make_shared<Film>(waiting_[r.film]());
    waiting_.erase(r.film);
  }
  return *film;
}

Json Darkroom::open(const uint8_t* data, size_t size) {
  Scene s;
  Decoded d = decodeRaw(data, size, &s);
  if (d.manifest["ok"] != true) return d.manifest;
  if (!s.width) {  // readable, but not something this version can print
    d.manifest["ok"] = false;
    d.manifest["error"] = "This file cannot be printed yet. " + d.manifest["blockers"][0].get<std::string>();
    return d.manifest;
  }
  decoded_ = std::move(d);
  setScene(std::move(s), fingerprint(data, size));
  return decoded_.manifest;
}
Json Darkroom::openPicture(const uint8_t* rgba, int width, int height, Primaries primaries, GainMap gain) {
  std::string id = fingerprint(rgba, size_t(width) * height * 4) + (primaries == Primaries::DisplayP3 ? "p3" : "");
  if (!gain.stops.empty()) id += fingerprint(gain.stops.data(), gain.stops.size() * sizeof(float));
  Scene s = sceneFromPicture(rgba, width, height, primaries, std::move(gain));
  const float extra = s.gain.stops.empty() ? 0 : *std::max_element(s.gain.stops.begin(), s.gain.stops.end());
  const size_t n = size_t(width) * height;
  std::array<uint64_t, 3> count{};
  for (uint8_t c : s.clip)
    for (int k = 0; k < 3; ++k) count[k] += c >> k & 1;
  Decoded d;
  d.manifest = {{"ok", true},
                {"approximate", true},
                {"wideColour", primaries == Primaries::DisplayP3},
                {"extraHighlightStops", extra},
                {"renderable", true},
                {"layout", {{"kind", "finished picture"}}},
                {"sizes", {{"oriented", {width, height}}}},
                {"clipping", {{"count", count}, {"fraction", {double(count[0]) / n, double(count[1]) / n, double(count[2]) / n}}}},
                {"warnings", {"This is a finished picture, not a RAW file. Its tone curve and colour changes stay in the print, so the result is approximate."}},
                {"blockers", Json::array()}};
  decoded_ = std::move(d);
  setScene(std::move(s), id);
  return decoded_.manifest;
}
void Darkroom::setScene(Scene s, std::string id) {
  scene_ = std::move(s);
  sceneId_ = std::move(id);
  otherRgb_ = {};
  quiet_ = false;
  extensionKey_ = "";
  previews_[0] = previews_[1] = {};
  full_ = {};
  job_ = {};
}

void Darkroom::buildLayers(const Recipe& r, Light& light) {
  Film& film = filmOf(r);
  const Engine& engine = film.engine;
  const int width = light.width, height = light.height;
  auto& layers = light.layers;
  // Area average of camera RGB, with any estimated highlights in place of clipped values.
  const int W = scene_.width, H = scene_.height;
  const double sx = double(W) / width, sy = double(H) / height;
  struct Split {
    int to;
    float first, second;
  };
  auto split = [](int n, int m, double scale) {
    std::vector<Split> s(n);
    for (int i = 0; i < n; ++i) {
      int a = std::min(int(i / scale), m - 1);
      double edge = (a + 1) * scale, first = std::clamp(edge - i, 0.0, 1.0);
      if (a == m - 1) first = 1;
      s[i] = {a, float(first / scale), float((1 - first) / scale)};
    }
    return s;
  };
  const auto cols = split(W, width, sx), rows = split(H, height, sy);
  layers.assign(size_t(width) * height * 3, 0);
  std::vector<float> line(size_t(width + 1) * 3);
  size_t next = 0;
  double before = 0, after = 0;
  for (int y = 0; y < H; ++y) {
    std::fill(line.begin(), line.end(), 0.f);
    const float* p = &scene_.rgb[size_t(y) * W * 3];
    for (int x = 0; x < W; ++x, p += 3) {
      const float* v = p;
      if (next < extension_.size() && extension_[next].pixel == size_t(y) * W + x) v = extension_[next++].rgb.data();
      const Split& s = cols[x];
      float* to = &line[size_t(s.to) * 3];
      for (int c = 0; c < 3; ++c) to[c] += s.first * v[c], to[c + 3] += s.second * v[c];
      before += p[1], after += v[1];
    }
    const Split& s = rows[y];
    float* a = &layers[size_t(s.to) * width * 3];
    for (int i = 0; i < width * 3; ++i) a[i] += s.first * line[i];
    if (s.second > 0) {
      float* b = a + size_t(width) * 3;
      for (int i = 0; i < width * 3; ++i) b[i] += s.second * line[i];
    }
  }
  light.addedEnergy = before > 0 ? after / before - 1 : 0;

  Mat m = scene_.toXyz;
  if (r.asShot) m = multiply(adaptation(multiply(scene_.toXyz, scene_.neutral), engine.balanceWhite()), m);
  float k[3][3];
  const double gain = std::exp2(scene_.baselineEV);
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) k[i][j] = float(m[i][j] * gain);
  if (!film.spectral) film.spectral = std::make_shared<SpectralLight>(engine);
  size_t outside = 0;
  for (size_t i = 0; i < layers.size(); i += 3) {
    const float a = layers[i], b = layers[i + 1], c = layers[i + 2];
    const float xyz[3] = {k[0][0] * a + k[0][1] * b + k[0][2] * c, k[1][0] * a + k[1][1] * b + k[1][2] * c, k[2][0] * a + k[2][1] * b + k[2][2] * c};
    outside += !film.spectral->apply(xyz, &layers[i]);
  }
  light.outsideShare = double(outside) / (layers.size() / 3);
}

namespace {
void scatter(const Profiles& p, int width, int height, std::vector<float>& layers) {
  const double um = gateMm(width, height)[0] * 1000 / width;
  const size_t n = size_t(width) * height;
  std::vector<float> direct(n), halo;
  for (int c = 0; c < 3; ++c) {
    for (size_t i = 0; i < n; ++i) direct[i] = layers[3 * i + c];
    halo = direct;
    blur(direct, width, height, p.coreSigmaUm[c] / um);
    blur(halo, width, height, p.haloSigmaUm[c] / um);
    const float share = float(p.haloShare[c]);
    for (size_t i = 0; i < n; ++i) layers[3 * i + c] = (1 - share) * direct[i] + share * halo[i];
  }
}

// A named experiment, not a measured effect: where one layer is exposed more than the others, it holds them back as
// it develops. Done on exposure, so greys, tone curves and grain stay those of the stock. Fades out towards black.
void couple(float k, std::vector<float>& layers) {
  for (size_t i = 0; i < layers.size(); i += 3) {
    float* v = &layers[i];
    float l[3], mean = 0;
    for (int c = 0; c < 3; ++c) mean += (l[c] = std::log(std::max(v[c], 0.f) + 1e-3f)) / 3;
    for (int c = 0; c < 3; ++c) v[c] *= std::exp(k * (l[c] - mean));
  }
}
std::string extensionKey(const std::string& scene, const Recipe& r) {
  return scene + (r.quiet ? "|quiet" : "") + (r.estimated ? "|est" + Json(r.maxExtensionEV).dump() : "|meas");
}
std::string lightKey(const std::string& scene, const Recipe& r) { return extensionKey(scene, r) + (r.asShot ? "|as-shot" : "|" + std::string(r.film == kDay ? "daylight" : "tungsten")) + "|" + r.stock; }
}  // namespace

Json Darkroom::prepareLight(const Recipe& r, int longEdge, Light& light) {
  Json computed = Json::array();
  const double scale = std::min(1.0, double(longEdge) / std::max(scene_.width, scene_.height));
  const int w = std::max(8, int(std::lround(scene_.width * scale))), h = std::max(8, int(std::lround(scene_.height * scale)));
  if (const std::string key = extensionKey(sceneId_, r); key != extensionKey_) {
    if (scene_.noise.known && r.quiet != quiet_) {
      if (otherRgb_.empty()) otherRgb_ = reduceNoise(scene_);
      scene_.rgb.swap(otherRgb_);
      quiet_ = r.quiet;
      computed.push_back("noise");
    }
    extension_ = r.estimated ? extendHighlights(scene_, r.maxExtensionEV) : std::vector<Extension>();
    extensionKey_ = key;
    computed.push_back("highlights");
  }
  if (const std::string key = lightKey(sceneId_, r) + "|" + std::to_string(w) + "x" + std::to_string(h); key != light.key) {
    light.key = "";
    light.width = w, light.height = h;
    buildLayers(r, light);
    const Profiles& p = filmOf(r).engine.profiles();
    scatter(p, w, h, light.layers);
    if (r.vivid) couple(float(p.vividCoupling), light.layers);
    light.key = key;
    computed.push_back("light");
  }
  return computed;
}

namespace {
std::string negativeIdentity(const std::string& scene, const Recipe& r) { return lightKey(scene, r) + "|" + Json(r.exposureEV).dump() + "|" + r.process; }
}  // namespace

Darkroom::Preview& Darkroom::developPreview(const Recipe& r, int longEdge, Json& computed) {
  const Engine& engine = filmOf(r).engine;
  const GrainModel& grain = filmOf(r).grain;
  if (!scene_.width) throw std::runtime_error("Open a photograph first.");
  if (longEdge < 16) throw std::runtime_error("The print size is too small.");
  Preview& v = previews_[longEdge > kMovingEdge];
  computed = prepareLight(r, longEdge, v.light);
  const int w = v.light.width, h = v.light.height;
  const std::string size = std::to_string(w) + "x" + std::to_string(h);
  const std::vector<float>& layers = v.light.layers;
  const std::string negativeKey = negativeIdentity(sceneId_, r) + "|" + size + "|" + std::to_string(r.seed);
  if (negativeKey != v.negativeKey) {
    const Preset& preset = engine.profiles().presets.at(r.process);
    constexpr int kSteps = 4096;
    std::array<std::vector<float>, 3> table;
    float lo[3], scaleT[3];
    for (int c = 0; c < 3; ++c) {
      const Curve& curve = preset.curves[c];
      lo[c] = float(curve.start());
      scaleT[c] = float(kSteps / (curve.end() - curve.start()));
      table[c].resize(kSteps + 2);
      for (int i = 0; i <= kSteps; ++i)
        table[c][i] = float(preset.fogDye[c] + curve(curve.start() + (curve.end() - curve.start()) * i / kSteps));
      table[c][kSteps + 1] = table[c][kSteps];
    }
    // How much the dye varies from pixel to pixel, from the grains that share one.
    std::array<std::vector<float>, 3> spread;
    if (previewGrain_) {
      const double pitch = gateMm(w, h)[0] * 1000 / w, lens = engine.profiles().lensSigmaUm;
      if (const std::string key = size + "|" + std::to_string(r.seed) + r.film; key != v.coarseKey) {
        std::array<double, 3> sigma;
        for (int c = 0; c < 3; ++c) sigma[c] = std::hypot(lens, grain.cloudSigma(c, "normal"));
        v.coarse = coarseGrain(r.seed, w, h, pitch, sigma);
        v.coarseKey = key;
      }
      constexpr int kEvery = 32;
      for (int c = 0; c < 3; ++c) {
        const Curve& curve = preset.curves[c];
        spread[c].resize(kSteps + 2);
        float a = 0;
        for (int i = 0; i <= kSteps; i += kEvery) {
          const float b = float(std::sqrt(grain.variance(c, curve.start() + (curve.end() - curve.start()) * i / kSteps, r.process)) / pitch);
          for (int k = 0; i && k < kEvery; ++k) spread[c][i - kEvery + k] = a + (b - a) * k / kEvery;
          a = b;
        }
        spread[c][kSteps] = spread[c][kSteps + 1] = a;
      }
    }
    const float gain = float(std::exp2(r.exposureEV));
    v.negative.resize(layers.size());
    for (size_t i = 0; i < layers.size(); i += 3)
      for (int c = 0; c < 3; ++c) {
        float t = (std::log10(std::max(layers[i + c] * gain, 1e-6f)) - lo[c]) * scaleT[c];
        t = std::clamp(t, 0.f, float(kSteps));
        int k = int(t);
        v.negative[i + c] = table[c][k] + (t - k) * (table[c][k + 1] - table[c][k]);
        if (previewGrain_) v.negative[i + c] = std::max(0.f, v.negative[i + c] + spread[c][k] * v.coarse[i + c]);
      }
    v.negativePixels = fingerprint(v.negative.data(), v.negative.size() * sizeof(float));
    v.negativeKey = negativeKey;
    computed.push_back("negative");
  }
  return v;
}

Json Darkroom::lightTable(const Json& recipe, int longEdge) {
  const Recipe r = parseRecipe(recipe);
  const Engine& engine = filmOf(r).engine;
  Json computed;
  const Preview& v = developPreview(r, longEdge, computed);
  if (const std::string key = r.film + r.process; key != tableKey_) table_ = engine.lightTableTransform(r.process), tableKey_ = key;
  tablePixels_.resize(v.negative.size() / 3 * 4);
  table_.apply(v.negative.data(), tablePixels_.data(), v.light.width, v.light.height);
  return {{"width", v.light.width}, {"height", v.light.height}, {"negativePixels", v.negativePixels}, {"computed", computed},
          {"bareFilm", engine.display(engine.lightTable(engine.profiles().presets.at(r.process).fogDye), Display::Proof)}};
}

Json Darkroom::render(const Json& recipe, int longEdge, bool draft) {
  const Recipe r = parseRecipe(recipe);
  const Engine& engine = filmOf(r).engine;
  const auto start = std::chrono::steady_clock::now();
  Json computed;
  Preview& v = developPreview(r, longEdge, computed);
  shown_ = longEdge > kMovingEdge;
  const int w = v.light.width, h = v.light.height;
  const std::string identity = negativeIdentity(sceneId_, r);
  const std::string printSettings = Json({r.printEV, r.cmy}).dump(), mode = r.display == Display::Proof ? "proof" : "optimised";
  const std::string transformKey = r.film + printSettings + mode + r.process + (draft ? "draft" : "");
  if (transformKey != transformKey_) {
    transform_ = engine.printTransform(r.printEV, r.cmy, r.display, r.process, draft ? 21 : 33);
    transformKey_ = transformKey;
  }
  if (const std::string key = v.negativeKey + "|" + transformKey; key != v.pixelsKey) {
    v.pixels.resize(size_t(w) * h * 4);
    transform_.apply(v.negative.data(), v.pixels.data(), w, h);
    v.pixelsKey = key;
    computed.push_back("print");
  }
  auto id = [](const std::string& s) { return fingerprint(s.data(), s.size()); };
  return {{"draft", draft}, {"width", w}, {"height", h}, {"gateMm", gateMm(scene_.width, scene_.height)}, {"frame", {scene_.width, scene_.height}},
          {"negative", id(identity)}, {"negativePixels", v.negativePixels}, {"print", id(identity + "|" + printSettings)},
          {"printPixels", fingerprint(v.pixels.data(), v.pixels.size())}, {"computed", computed},
          {"addedLight", v.light.addedEnergy}, {"outOfRangeShare", v.light.outsideShare},
          {"milliseconds", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count()}};
}

namespace {
// Which part of a curve a value is on, by how steep the curve is there.
const char* place(const Curve& c, double x) {
  auto slope = [&](double at) { return (c(at + 0.05) - c(at - 0.05)) / 0.1; };
  double most = 0;
  for (double at = c.start(); at <= c.end(); at += 0.05) most = std::max(most, slope(at));
  if (slope(x) >= 0.5 * most) return "straight";
  return c(x) < 0.5 * (c.front() + c.back()) ? "start" : "end";
}
Json drawn(const Curves& curves, const Vec3& zero, const Vec3& fog) {  // points for a chart, in stops from mid grey
  constexpr int kPoints = 60;
  Json all = Json::array();
  for (int c = 0; c < 3; ++c) {
    Json line = Json::array();
    for (int i = 0; i <= kPoints; ++i) {
      const double x = curves[c].start() + (curves[c].end() - curves[c].start()) * i / kPoints;
      line.push_back({(x - zero[c]) / std::log10(2.0), fog[c] + curves[c](x)});
    }
    all.push_back(line);
  }
  return all;
}
}  // namespace

Json Darkroom::marks(const Json& recipe, int longEdge) {
  // Within about 1% of paper white or of the deepest black, as shown on screen, nothing can be told apart.
  constexpr float kWhite = 252 / 255.f, kBlack = 3 / 255.f;
  constexpr double kClippedShare = 0.25;  // of the camera's pixels behind one preview pixel, so small lamps still count
  const Recipe r = parseRecipe(recipe);
  const Engine& engine = filmOf(r).engine;
  if (!scene_.width) throw std::runtime_error("Open a photograph first.");
  if (longEdge < 16) throw std::runtime_error("The print size is too small.");
  Light& stage = previews_[longEdge > kMovingEdge].light;
  prepareLight(r, longEdge, stage);
  const int w = stage.width, h = stage.height;
  // Judged by the screen view, which spreads the paper's range from black to white, whichever view is chosen.
  if (const std::string key = r.film + Json({r.printEV, r.cmy, r.process}).dump(); key != markKey_) {
    markTransform_ = engine.printTransform(r.printEV, r.cmy, Display::Optimised, r.process);
    markKey_ = key;
  }
  const Preset& preset = engine.profiles().presets.at(r.process);
  constexpr int kSteps = 2048;
  std::array<std::vector<float>, 3> dye;
  float lo[3], scale[3];
  for (int c = 0; c < 3; ++c) {
    const Curve& curve = preset.curves[c];
    lo[c] = float(curve.start()), scale[c] = float(kSteps / (curve.end() - curve.start()));
    for (int i = 0; i <= kSteps; ++i) dye[c].push_back(float(preset.fogDye[c] + curve(curve.start() + (curve.end() - curve.start()) * i / kSteps)));
  }
  const float gain = float(std::exp2(r.exposureEV));
  std::array<size_t, 4> count{};
  marks_.assign(size_t(w) * h, kNone);
  for (int y = 0; y < h; ++y) {
    const int sy0 = int(int64_t(y) * scene_.height / h), sy1 = std::max(sy0 + 1, int(int64_t(y + 1) * scene_.height / h));
    for (int x = 0; x < w; ++x) {
      const int sx0 = int(int64_t(x) * scene_.width / w), sx1 = std::max(sx0 + 1, int(int64_t(x + 1) * scene_.width / w));
      int lost = 0;
      for (int j = sy0; j < sy1; ++j)
        for (int i = sx0; i < sx1; ++i) lost += scene_.clip[size_t(j) * scene_.width + i] != 0;
      const size_t at = size_t(y) * w + x;
      if (lost >= kClippedShare * (sx1 - sx0) * (sy1 - sy0)) {
        marks_[at] = kCameraClipped;
      } else {
        float d[3], rgb[3];
        for (int c = 0; c < 3; ++c) {
          const float t = (std::log10(std::max(stage.layers[3 * at + c] * gain, 1e-6f)) - lo[c]) * scale[c];
          d[c] = dye[c][int(std::clamp(t, 0.f, float(kSteps)) + 0.5f)];
        }
        markTransform_.apply(d, rgb);
        if (std::min({rgb[0], rgb[1], rgb[2]}) >= kWhite) marks_[at] = kPrintWhite;
        else if (std::max({rgb[0], rgb[1], rgb[2]}) <= kBlack) marks_[at] = kPrintBlack;
      }
      ++count[marks_[at]];
    }
  }
  const double n = double(w) * h;
  return {{"width", w}, {"height", h}, {"shares", {{"camera", count[kCameraClipped] / n}, {"white", count[kPrintWhite] / n}, {"black", count[kPrintBlack] / n}}}};
}

Json Darkroom::inspect(const Json& recipe, int longEdge, double x, double y) {
  const Recipe r = parseRecipe(recipe);
  const Engine& engine = filmOf(r).engine;
  if (!scene_.width) throw std::runtime_error("Open a photograph first.");
  if (longEdge < 16) throw std::runtime_error("The print size is too small.");
  if (!(x >= 0 && x <= 1 && y >= 0 && y <= 1)) throw std::runtime_error("The spot is outside the print.");
  Light& stage = previews_[longEdge > kMovingEdge].light;
  prepareLight(r, longEdge, stage);
  const int w = stage.width, h = stage.height, cx = std::min(int(x * w), w - 1), cy = std::min(int(y * h), h - 1);
  constexpr int kReach = 2;
  const int x0 = std::max(0, cx - kReach), x1 = std::min(w, cx + kReach + 1), y0 = std::max(0, cy - kReach), y1 = std::min(h, cy + kReach + 1);
  Vec3 light{};
  for (int j = y0; j < y1; ++j)
    for (int i = x0; i < x1; ++i)
      for (int c = 0; c < 3; ++c) light[c] += stage.layers[3 * (size_t(j) * w + i) + c] / double((x1 - x0) * (y1 - y0));
  // The same area in the photograph, for how much of it was clipped.
  const int sx0 = int(int64_t(x0) * scene_.width / w), sx1 = int(int64_t(x1) * scene_.width / w), sy0 = int(int64_t(y0) * scene_.height / h), sy1 = int(int64_t(y1) * scene_.height / h);
  size_t lost = 0;
  for (int j = sy0; j < sy1; ++j)
    for (int i = sx0; i < sx1; ++i) lost += scene_.clip[size_t(j) * scene_.width + i] != 0;

  const Preset& preset = engine.profiles().presets.at(r.process);
  const Curves& paperCurves = engine.profiles().paperCurves;
  const Vec3 dye = engine.develop(light, r.exposureEV, r.process);
  const PrintTrace print = engine.trace(dye, r.printEV, r.cmy);
  const Vec3 zero = engine.trace(engine.develop({1, 1, 1}, 0, "normal"), 0, {0, 0, 0}).logH;  // mid grey, standard print
  Vec3 stops{}, paperStops{};
  Json filmPlace = Json::array(), paperPlace = Json::array();
  for (int c = 0; c < 3; ++c) {
    const double logH = std::log10(std::max(light[c] * std::exp2(r.exposureEV), 1e-6));
    stops[c] = logH / std::log10(2.0), paperStops[c] = (print.logH[c] - zero[c]) / std::log10(2.0);
    filmPlace.push_back(place(preset.curves[c], logH)), paperPlace.push_back(place(paperCurves[c], print.logH[c]));
  }
  return {{"clipped", double(lost) / std::max(1, (sx1 - sx0) * (sy1 - sy0))},
          {"light", stops},
          {"film", {{"dye", dye}, {"place", filmPlace}}},
          {"paper", {{"light", paperStops}, {"dye", print.dye}, {"place", paperPlace}}},
          {"print", {{"brightness", print.xyz[1] / engine.calibration().paperWhiteXYZ[1]}, {"rgb", engine.display(print.xyz, r.display)}}},
          {"curves", {{"film", drawn(preset.curves, {0, 0, 0}, preset.fogDye)}, {"paper", drawn(paperCurves, zero, {0, 0, 0})}}}};
}

namespace {
constexpr int kTilePixels = 64;       // at most this many output pixels to a side
constexpr int kFastTilePixels = 256;  // without single grains, handing tiles over takes longer than making small ones
constexpr double kTileUm = 500;       // and about this much film, which sets the time per tile
struct Decode {  // encoded sRGB, 0 to 1, to light
  std::array<float, 4097> v;
  Decode() {
    for (int i = 0; i <= 4096; ++i) {
      const double e = i / 4096.0;
      v[i] = float(e <= 0.04045 ? e / 12.92 : std::pow((e + 0.055) / 1.055, 2.4));
    }
  }
  float operator()(float e) const {
    const float t = e * 4096;
    const int i = std::min(int(t), 4095);
    return v[i] + (t - i) * (v[i + 1] - v[i]);
  }
};
double encode(double v) { return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(std::min(v, 1.0), 1 / 2.4) - 0.055; }
}  // namespace

Json Darkroom::beginReference(const Json& recipe, int longEdge, Region region, ReferenceOptions options) {
  const Recipe r = parseRecipe(recipe);
  if (!scene_.width) throw std::runtime_error("Open a photograph first.");
  const int s = options.samples;
  if (s != 1 && s != 4 && s != 16 && s != 64 && s != 256) throw std::runtime_error("Samples must be 1, 4, 16, 64 or 256.");
  const int source = std::max(scene_.width, scene_.height);
  if (longEdge == 0) longEdge = source;
  if (longEdge < 16 || longEdge > 20000) throw std::runtime_error("The print size must be between 16 and 20000 pixels.");
  if (options.fast && options.negative) throw std::runtime_error("The fast path makes prints only.");
  job_ = {};
  const Json computed = prepareLight(r, longEdge, full_);
  Job job;
  job.film = &filmOf(r);
  const double enlarge = std::max(1.0, double(longEdge) / source);
  FrameJob& f = job.frame;
  f = {r, options, int(std::lround(full_.width * enlarge)), int(std::lround(full_.height * enlarge)), full_.width, full_.height};
  if (!region.width && !region.height) region = {0, 0, f.width, f.height};
  if (region.width < 1 || region.height < 1 || region.width > f.width || region.height > f.height)
    throw std::runtime_error("The close-up is larger than the frame.");
  region.x = std::clamp(region.x, 0, f.width - region.width);
  region.y = std::clamp(region.y, 0, f.height - region.height);
  const double pitch = gateMm(f.width, f.height)[0] * 1000 / f.width;
  job.region = region;
  job.tileSide = options.fast ? kFastTilePixels : std::clamp(int(kTileUm / pitch), 1, kTilePixels);
  job.columns = (region.width + job.tileSide - 1) / job.tileSide;
  job.tiles = job.columns * ((region.height + job.tileSide - 1) / job.tileSide);
  prepareFineTransform(r, options.negative);
  if (options.fast) job.fast = fastTables(job.film->engine.profiles(), job.film->grain, f);
  const size_t n = size_t(region.width) * region.height;
  if (options.keepPixels) job.pixels.assign(n * 4, 255);
  if (options.keepDyes) job.dyes.assign(n * 3, 0);
  job_ = std::move(job);
  return {{"tiles", job_.tiles}, {"region", {region.x, region.y, region.width, region.height}}, {"width", job_.frame.width}, {"height", job_.frame.height},
          {"light", {full_.width, full_.height}}, {"umPerPixel", pitch}, {"samples", s}, {"seed", r.seed}, {"computed", computed}};
}
void Darkroom::prepareFineTransform(const Recipe& r, bool negative) {
  const Engine& engine = filmOf(r).engine;
  const std::string key = r.film + (negative ? "negative|" + r.process : Json({r.printEV, r.cmy, r.process, r.display == Display::Proof}).dump());
  if (key != fineTransformKey_) {
    fineTransform_ = negative ? engine.lightTableTransform(r.process, 65) : engine.printTransform(r.printEV, r.cmy, r.display, r.process, 65);
    fineTransformKey_ = key;
  }
}
void Darkroom::endReference() { full_ = {}, job_ = {}; }

TilePatch Darkroom::referencePatch(int index) const {
  if (index < 0 || index >= job_.tiles || full_.key.empty()) throw std::runtime_error("There is no such tile.");
  const Region& region = job_.region;
  const FrameJob& job = job_.frame;
  TilePatch patch;
  Region& t = patch.tile;
  t.x = region.x + index % job_.columns * job_.tileSide, t.y = region.y + index / job_.columns * job_.tileSide;
  t.width = std::min(job_.tileSide, region.x + region.width - t.x), t.height = std::min(job_.tileSide, region.y + region.height - t.y);
  // Enough light for the blur, the largest grain and one film cell.
  const double pitch = gateMm(job.width, job.height)[0] * 1000 / job.width, lightPitch = gateMm(full_.width, full_.height)[0] * 1000 / full_.width;
  const double reach = 3.5 * job_.film->engine.profiles().lensSigmaUm + 3 * pitch + job_.film->grain.maxRadius() + kGrainCellUm + 2 * lightPitch;
  auto from = [&](int v) { return std::max(0, int(std::floor((v * pitch - reach) / lightPitch))); };
  auto to = [&](int v, int most) { return std::min(most, int(std::ceil((v * pitch + reach) / lightPitch))); };
  Region& l = patch.light;
  l.x = from(t.x), l.y = from(t.y), l.width = to(t.x + t.width, full_.width) - l.x, l.height = to(t.y + t.height, full_.height) - l.y;
  const float gain = float(std::exp2(job.recipe.exposureEV));
  const size_t n = size_t(l.width) * l.height;
  patch.logH.resize(3 * n);
  for (int y = 0; y < l.height; ++y)
    for (int x = 0; x < l.width; ++x)
      for (int c = 0; c < 3; ++c)
        patch.logH[c * n + size_t(y) * l.width + x] = std::log10(std::max(full_.layers[3 * (size_t(l.y + y) * full_.width + l.x + x) + c] * gain, 1e-6f));
  return patch;
}
void Darkroom::renderReferenceTile(int index) {
  const TilePatch patch = referencePatch(index);
  const TileImage image = renderPatch(patch);
  const Region &t = patch.tile, &region = job_.region;
  for (int y = 0; y < t.height; ++y) {
    const size_t to = size_t(t.y - region.y + y) * region.width + t.x - region.x, from = size_t(y) * t.width;
    if (!job_.pixels.empty()) std::copy_n(&image.pixels[4 * from], 4 * t.width, &job_.pixels[4 * to]);
    if (!job_.dyes.empty()) std::copy_n(&image.dyes[3 * from], 3 * t.width, &job_.dyes[3 * to]);
  }
}
void Darkroom::beginPatches(const Json& recipe, int width, int height, int lightWidth, int lightHeight, ReferenceOptions options) {
  const Recipe r = parseRecipe(recipe);
  job_ = {};
  job_.film = &filmOf(r);
  job_.frame = {r, options, width, height, lightWidth, lightHeight};
  if (options.fast) job_.fast = fastTables(job_.film->engine.profiles(), job_.film->grain, job_.frame);
  prepareFineTransform(r, options.negative);
}
TileImage Darkroom::renderPatch(const TilePatch& patch) const {
  if (job_.frame.options.fast) return renderFastTile(job_.fast, fineTransform_, job_.frame, patch);
  return renderTile(job_.film->engine.profiles(), job_.film->grain, fineTransform_, job_.frame, patch);
}

// --- the fast path. Grains are not drawn. Each pixel gets the mean dye for its light and a random part with the variance
// that its grains would have, both from the same model. What the drawn film does between pixels (reading light along
// straight lines, dye clouds, the lens, averaging over the pixel) becomes one small blur for each.
FastTables fastTables(const Profiles& p, const GrainModel& grain, const FrameJob& job) {
  FastTables t;
  const Preset& preset = p.presets.at(job.recipe.process);
  const double pitch = gateMm(job.width, job.height)[0] * 1000 / job.width;
  for (int c = 0; c < 3; ++c) {
    const Curve& curve = preset.curves[c];
    t.low[c] = float(curve.start()), t.scale[c] = float(FastTables::kSteps / (curve.end() - curve.start()));
    const double sigma = std::hypot(p.lensSigmaUm, grain.cloudSigma(c, job.recipe.process)) / pitch, lens = p.lensSigmaUm / pitch;
    // How much of something at a distance reaches a pixel: a bell curve averaged over one or more boxes a pixel wide.
    auto shape = [](double at, double spread, int boxes) {
      constexpr int kParts = 32;
      spread = std::max(spread, 0.02);
      double sum = 0;
      const int more = boxes > 1 ? kParts : 1, most = boxes > 2 ? kParts : 1;
      for (int i = 0; i < more; ++i)
        for (int j = 0; j < most; ++j) {
          const double x = at + (boxes > 1 ? (i + 0.5) / kParts - 0.5 : 0) + (boxes > 2 ? (j + 0.5) / kParts - 0.5 : 0), k = 1 / (spread * std::sqrt(2.0));
          sum += 0.5 * (std::erf((x + 0.5) * k) - std::erf((x - 0.5) * k));
        }
      return sum / (more * most);
    };
    // The picture also passes straight lines between samples of light, two boxes more where each pixel has a sample.
    double all = 0;
    for (int k = 0; k <= FastTables::kReach; ++k) {
      t.blur[c][k] = float(shape(k, lens, job.width == job.lightWidth ? 3 : 1));
      all += (k ? 2 : 1) * t.blur[c][k];
    }
    for (float& w : t.blur[c]) w /= float(all);
    // Grains vary from pixel to pixel with this likeness at each distance. The weights that turn independent values into
    // such ones have the square root of its spectrum.
    double alike[2 * FastTables::kReach + 1], kept = 0;
    for (int k = 0; k <= 2 * FastTables::kReach; ++k) alike[k] = shape(k, sigma * std::sqrt(2.0), 2);
    constexpr int kWaves = 256;
    double weight[FastTables::kReach + 1]{};
    for (int w = 0; w < kWaves; ++w) {
      const double wave = 3.14159265358979 * (w + 0.5) / kWaves;
      double s = alike[0];
      for (int k = 1; k <= 2 * FastTables::kReach; ++k) s += 2 * alike[k] * std::cos(k * wave);
      for (int k = 0; k <= FastTables::kReach; ++k) weight[k] += std::sqrt(std::max(0.0, s)) * std::cos(k * wave) / kWaves;
    }
    for (int k = 0; k <= FastTables::kReach; ++k) kept += (k ? 2 : 1) * weight[k] * weight[k];
    const double power = std::sqrt(alike[0] / kept);  // makes up for what lies further away
    for (int k = 0; k <= FastTables::kReach; ++k) t.soften[c][k] = float(weight[k] * power);
    constexpr int kEvery = 32;
    t.dye[c].resize(FastTables::kSteps + 2), t.spread[c].resize(FastTables::kSteps + 2);
    double a = 0;
    for (int i = 0; i <= FastTables::kSteps; ++i) {
      const double at = curve.start() + (curve.end() - curve.start()) * i / FastTables::kSteps;
      t.dye[c][i] = float(preset.fogDye[c] + curve(at));
      if (i % kEvery) continue;
      const double b = std::sqrt(grain.variance(c, at, job.recipe.process)) / pitch;
      for (int k = 0; i && k < kEvery; ++k) t.spread[c][i - kEvery + k] = float(a + (b - a) * k / kEvery);
      t.spread[c][i] = float(a = b);
    }
    t.dye[c].back() = t.dye[c][FastTables::kSteps], t.spread[c].back() = t.spread[c][FastTables::kSteps];
  }
  return t;
}
TileImage renderFastTile(const FastTables& tables, const PrintTransform& transform, const FrameJob& job, const TilePatch& patch) {
  const int w = patch.tile.width, h = patch.tile.height;
  constexpr int kEdge = FastTables::kReach;
  const int W = w + 2 * kEdge, H = h + 2 * kEdge;
  const double pitch = gateMm(job.width, job.height)[0] * 1000 / job.width;
  LightPlane light;
  light.width = patch.light.width, light.height = patch.light.height, light.left = patch.light.x, light.top = patch.light.y;
  light.pitch = gateMm(job.lightWidth, job.lightHeight)[0] * 1000 / job.lightWidth;
  const size_t samples = size_t(light.width) * light.height;
  std::array<std::vector<float>, 3> dye;
  std::vector<float> mean(size_t(W) * H), spread(size_t(W) * H), noise(size_t(W) * H), across(size_t(W) * H);
  for (int c = 0; c < 3; ++c) {
    light.logH.assign(patch.logH.begin() + c * samples, patch.logH.begin() + (c + 1) * samples);
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        const int px = patch.tile.x + x - kEdge, py = patch.tile.y + y - kEdge;
        const float at = light.at(float((px + 0.5) * pitch), float((py + 0.5) * pitch));
        const float t = std::clamp((at - tables.low[c]) * tables.scale[c], 0.f, float(FastTables::kSteps));
        const int k = int(t);
        const size_t i = size_t(y) * W + x;
        mean[i] = tables.dye[c][k] + (t - k) * (tables.dye[c][k + 1] - tables.dye[c][k]);
        spread[i] = tables.spread[c][k];
        noise[i] = job.options.grain ? noiseAt(job.recipe.seed, c, px, py) : 0;
      }
    auto filter = [&](std::vector<float>& v, const FastTables::Weights& weight) {  // across, then down; outer pixels are only read
      auto pass = [&](const std::vector<float>& from, std::vector<float>& to, int step, int top) {
        for (int y = top; y < H - top; ++y) {
          const float* p = &from[size_t(y) * W];
          float* q = &to[size_t(y) * W];
          for (int x = kEdge; x < W - kEdge; ++x) q[x] = weight[0] * p[x];
          for (int k = 1; k <= kEdge; ++k)
            for (int x = kEdge; x < W - kEdge; ++x) q[x] += weight[k] * (p[x - k * step] + p[x + k * step]);
        }
      };
      pass(v, across, 1, 0);
      pass(across, v, W, kEdge);
    };
    filter(mean, tables.blur[c]);
    filter(noise, tables.soften[c]);
    dye[c].resize(size_t(w) * h);
    for (int y = 0; y < h; ++y)
      for (int x = 0; x < w; ++x) {
        const size_t i = size_t(y + kEdge) * W + x + kEdge;
        dye[c][size_t(y) * w + x] = std::max(0.f, mean[i] + spread[i] * noise[i]);
      }
  }
  TileImage out;
  out.pixels.assign(size_t(w) * h * 4, 255);
  if (job.options.sixteen) out.deep.resize(size_t(w) * h * 3);
  if (job.options.keepDyes) out.dyes.resize(size_t(w) * h * 3);
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      const size_t i = size_t(y) * w + x;
      const float a[3] = {dye[0][i], dye[1][i], dye[2][i]};
      float rgb[3];
      transform.apply(a, rgb);
      for (int c = 0; c < 3; ++c) {
        const float v = std::clamp(rgb[c], 0.f, 1.f);
        out.pixels[4 * i + c] = uint8_t(std::min(255.f, 255 * v + float(ditherAt(patch.tile.x + x, patch.tile.y + y, c) >> 16) * kDitherUnit + 1e-6f));
        if (!out.deep.empty()) out.deep[3 * i + c] = uint16_t(std::lround(65535 * v));
        if (!out.dyes.empty()) out.dyes[3 * i + c] = a[c];
      }
    }
  return out;
}

TileImage renderTile(const Profiles& p, const GrainModel& grain, const PrintTransform& transform, const FrameJob& job, const TilePatch& patch) {
  static const Decode decode;
  const Preset& preset = p.presets.at(job.recipe.process);
  const int w = patch.tile.width, h = patch.tile.height;
  const double pitch = gateMm(job.width, job.height)[0] * 1000 / job.width;
  const int side = int(std::lround(std::sqrt(job.options.samples)));
  const double cell = pitch / side, sigma = p.lensSigmaUm / cell;
  const int margin = int(std::ceil(3.5 * sigma)) + 1;
  LightPlane light;
  light.width = patch.light.width, light.height = patch.light.height, light.left = patch.light.x, light.top = patch.light.y;
  light.pitch = gateMm(job.lightWidth, job.lightHeight)[0] * 1000 / job.lightWidth;
  const size_t samples = size_t(light.width) * light.height;
  std::array<DyePlane, 3> dye;
  for (int c = 0; c < 3; ++c) {
    light.logH.assign(patch.logH.begin() + c * samples, patch.logH.begin() + (c + 1) * samples);
    DyePlane& d = dye[c];
    d.width = w * side + 2 * margin, d.height = h * side + 2 * margin, d.cell = cell;
    d.x0 = patch.tile.x * pitch - margin * cell, d.y0 = patch.tile.y * pitch - margin * cell;
    d.dye.assign(size_t(d.width) * d.height, float(preset.fogDye[c]));
    if (job.options.grain) {
      depositGrains(grain, job.recipe.process, preset.cloudScale, c, job.recipe.seed, light, d);
    } else {
      for (int y = 0; y < d.height; ++y)
        for (int x = 0; x < d.width; ++x)
          d.dye[size_t(y) * d.width + x] += float(preset.curves[c](light.at(float(d.x0 + (x + 0.5) * cell), float(d.y0 + (y + 0.5) * cell))));
    }
    // The enlarger lens. Blurring dye instead of light is close for the small changes between neighbouring cells.
    blur(d.dye, d.width, d.height, sigma);
  }
  TileImage out;
  out.pixels.assign(size_t(w) * h * 4, 255);
  if (job.options.sixteen) out.deep.resize(size_t(w) * h * 3);
  if (job.options.keepDyes) out.dyes.resize(size_t(w) * h * 3);
  const double share = 1.0 / job.options.samples;
  const int stride = dye[0].width;
  for (int y = 0; y < h; ++y)
    for (int x = 0; x < w; ++x) {
      double sum[3]{}, amount[3]{};
      for (int j = 0; j < side; ++j) {
        size_t at = size_t(margin + y * side + j) * stride + margin + x * side;
        for (int i = 0; i < side; ++i, ++at) {
          const float a[3] = {dye[0].dye[at], dye[1].dye[at], dye[2].dye[at]};
          float rgb[3];
          transform.apply(a, rgb);
          for (int c = 0; c < 3; ++c) sum[c] += decode(rgb[c]), amount[c] += a[c];
        }
      }
      const size_t to = size_t(y) * w + x;
      for (int c = 0; c < 3; ++c) {
        const double v = encode(sum[c] * share);
        const double dither = (ditherAt(patch.tile.x + x, patch.tile.y + y, c) >> 16) * double(kDitherUnit);
        out.pixels[4 * to + c] = uint8_t(std::clamp(255 * v + dither + 1e-6, 0.0, 255.0));
        if (!out.deep.empty()) out.deep[3 * to + c] = uint16_t(std::lround(65535 * v));
        if (!out.dyes.empty()) out.dyes[3 * to + c] = float(amount[c] * share);
      }
    }
  return out;
}
}  // namespace darkroom
