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
  choice(j, "", "stock", {"night-500t@1"});
  choice(j, "", "fit", {"contain"});
  choice(j, "print", "paper", {"colour-paper@1"});
  choice(j, "print", "enlarger", {"enlarger@1"});
  choice(j, "print", "calibration", {"print-calibration@1"});
  choice(j, "print", "view", {"D50"});
  Recipe r;
  r.asShot = choice(j, "source", "balance", {"tungsten", "as-shot"}) == "as-shot";
  r.estimated = choice(j, "reconstruction", "highlights", {"estimated", "measured"}) == "estimated";
  r.maxExtensionEV = number(j, "reconstruction", "maxExtensionEV", 0, 6);
  r.exposureEV = number(j, "", "exposureEV", -5, 5);
  r.process = choice(j, "", "process", {"normal"});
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
Json Darkroom::openPicture(const uint8_t* rgba, int width, int height) {
  Scene s = sceneFromSrgb(rgba, width, height);
  const size_t n = size_t(width) * height;
  std::array<uint64_t, 3> count{};
  for (uint8_t c : s.clip)
    for (int k = 0; k < 3; ++k) count[k] += c >> k & 1;
  Decoded d;
  d.manifest = {{"ok", true},
                {"approximate", true},
                {"renderable", true},
                {"layout", {{"kind", "finished picture"}}},
                {"sizes", {{"oriented", {width, height}}}},
                {"clipping", {{"count", count}, {"fraction", {double(count[0]) / n, double(count[1]) / n, double(count[2]) / n}}}},
                {"warnings", {"This is a finished picture, not a RAW file. Its tone curve and colour changes stay in the print, so the result is approximate."}},
                {"blockers", Json::array()}};
  decoded_ = std::move(d);
  setScene(std::move(s), fingerprint(rgba, n * 4));
  return decoded_.manifest;
}
void Darkroom::setScene(Scene s, std::string id) {
  scene_ = std::move(s);
  sceneId_ = std::move(id);
  extensionKey_ = layersKey_ = negativeKey_ = pixelsKey_ = "";
}

void Darkroom::buildLayers(const Recipe& r) {
  // Area average of camera RGB, with any estimated highlights in place of clipped values.
  const int W = scene_.width, H = scene_.height;
  const double sx = double(W) / width_, sy = double(H) / height_;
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
  const auto cols = split(W, width_, sx), rows = split(H, height_, sy);
  layers_.assign(size_t(width_) * height_ * 3, 0);
  std::vector<float> line(size_t(width_ + 1) * 3);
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
    float* a = &layers_[size_t(s.to) * width_ * 3];
    for (int i = 0; i < width_ * 3; ++i) a[i] += s.first * line[i];
    if (s.second > 0) {
      float* b = a + size_t(width_) * 3;
      for (int i = 0; i < width_ * 3; ++i) b[i] += s.second * line[i];
    }
  }
  addedEnergy_ = before > 0 ? after / before - 1 : 0;

  Mat m = scene_.toXyz;
  if (r.asShot) m = multiply(adaptation(multiply(scene_.toXyz, scene_.neutral), engine_.balanceWhite()), m);
  m = multiply(engine_.layerFit().matrix, m);
  float k[3][3];
  const double gain = std::exp2(scene_.baselineEV);
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) k[i][j] = float(m[i][j] * gain);
  size_t below = 0;
  for (size_t i = 0; i < layers_.size(); i += 3) {
    const float a = layers_[i], b = layers_[i + 1], c = layers_[i + 2];
    for (int j = 0; j < 3; ++j) {
      float v = k[j][0] * a + k[j][1] * b + k[j][2] * c;
      below += v <= 0;
      layers_[i + j] = v;
    }
  }
  negativeShare_ = double(below) / layers_.size();
}

void Darkroom::scatter() {
  const Profiles& p = engine_.profiles();
  const double um = gateMm(width_, height_)[0] * 1000 / width_;
  const size_t n = size_t(width_) * height_;
  std::vector<float> direct(n), halo;
  for (int c = 0; c < 3; ++c) {
    for (size_t i = 0; i < n; ++i) direct[i] = layers_[3 * i + c];
    halo = direct;
    blur(direct, width_, height_, p.coreSigmaUm[c] / um);
    blur(halo, width_, height_, p.haloSigmaUm[c] / um);
    const float share = float(p.haloShare[c]);
    for (size_t i = 0; i < n; ++i) layers_[3 * i + c] = (1 - share) * direct[i] + share * halo[i];
  }
}

Json Darkroom::render(const Json& recipe, int longEdge, bool draft) {
  const Recipe r = parseRecipe(recipe);
  if (!scene_.width) throw std::runtime_error("Open a photograph first.");
  if (longEdge < 16) throw std::runtime_error("The print size is too small.");
  const auto start = std::chrono::steady_clock::now();
  Json computed = Json::array();
  const int side = std::max(scene_.width, scene_.height);
  const double scale = std::min(1.0, double(longEdge) / side);
  const int w = std::max(8, int(std::lround(scene_.width * scale))), h = std::max(8, int(std::lround(scene_.height * scale)));
  const std::string size = std::to_string(w) + "x" + std::to_string(h);

  const std::string extensionKey = sceneId_ + (r.estimated ? "|est" + Json(r.maxExtensionEV).dump() : "|meas");
  if (extensionKey != extensionKey_) {
    extension_ = r.estimated ? extendHighlights(scene_, r.maxExtensionEV) : std::vector<Extension>();
    extensionKey_ = extensionKey;
    computed.push_back("highlights");
  }
  const std::string lightKey = extensionKey + (r.asShot ? "|as-shot" : "|tungsten"), layersKey = lightKey + "|" + size;
  if (layersKey != layersKey_) {
    layersKey_ = "";
    width_ = w, height_ = h;
    buildLayers(r);
    scatter();
    layersKey_ = layersKey;
    computed.push_back("light");
  }
  const std::string identity = lightKey + "|" + Json(r.exposureEV).dump() + "|" + r.process, negativeKey = identity + "|" + size;
  if (negativeKey != negativeKey_) {
    const Preset& preset = engine_.profiles().presets.at(r.process);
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
    const float gain = float(std::exp2(r.exposureEV));
    negative_.resize(layers_.size());
    for (size_t i = 0; i < layers_.size(); i += 3)
      for (int c = 0; c < 3; ++c) {
        float t = (std::log10(std::max(layers_[i + c] * gain, 1e-6f)) - lo[c]) * scaleT[c];
        t = std::clamp(t, 0.f, float(kSteps));
        int k = int(t);
        negative_[i + c] = table[c][k] + (t - k) * (table[c][k + 1] - table[c][k]);
      }
    negativePixels_ = fingerprint(negative_.data(), negative_.size() * sizeof(float));
    negativeKey_ = negativeKey;
    computed.push_back("negative");
  }
  const std::string printSettings = Json({r.printEV, r.cmy}).dump(), mode = r.display == Display::Proof ? "proof" : "optimised";
  const std::string transformKey = printSettings + mode + r.process + (draft ? "draft" : "");
  if (transformKey != transformKey_) {
    transform_ = engine_.printTransform(r.printEV, r.cmy, r.display, r.process, draft ? 21 : 33);
    transformKey_ = transformKey;
  }
  if (const std::string key = negativeKey + "|" + transformKey; key != pixelsKey_) {
    pixels_.resize(size_t(w) * h * 4);
    for (size_t i = 0, n = size_t(w) * h; i < n; ++i) {
      float rgb[3];
      transform_.apply(&negative_[3 * i], rgb);
      for (int c = 0; c < 3; ++c) pixels_[4 * i + c] = uint8_t(rgb[c] * 255 + 0.5f);
      pixels_[4 * i + 3] = 255;
    }
    pixelsKey_ = key;
    computed.push_back("print");
  }
  auto id = [](const std::string& s) { return fingerprint(s.data(), s.size()); };
  return {{"draft", draft}, {"width", w}, {"height", h}, {"gateMm", gateMm(scene_.width, scene_.height)},
          {"negative", id(identity)}, {"negativePixels", negativePixels_}, {"print", id(identity + "|" + printSettings)},
          {"printPixels", fingerprint(pixels_.data(), pixels_.size())}, {"computed", computed},
          {"addedLight", addedEnergy_}, {"outOfRangeShare", negativeShare_},
          {"milliseconds", std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count()}};
}
}  // namespace darkroom
