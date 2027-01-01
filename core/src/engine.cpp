#include "engine.hpp"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace darkroom {
namespace {
constexpr double kLn10 = 2.302585092994045684;
constexpr int kPaperLevels = 1024;
constexpr double kFloor = 1e-6;  // relative exposure floor before the logarithm

using Mat3 = std::array<Vec3, 3>;
Vec3 solve(Mat3 a, Vec3 b) {  // Gaussian elimination with pivoting
  for (int c = 0; c < 3; ++c) {
    int p = c;
    for (int r = c + 1; r < 3; ++r)
      if (std::abs(a[r][c]) > std::abs(a[p][c])) p = r;
    if (std::abs(a[p][c]) < 1e-14) throw std::runtime_error("calibration equations are singular");
    std::swap(a[c], a[p]);
    std::swap(b[c], b[p]);
    for (int r = 0; r < 3; ++r) {
      if (r == c) continue;
      double f = a[r][c] / a[c][c];
      for (int k = c; k < 3; ++k) a[r][k] -= f * a[c][k];
      b[r] -= f * b[c];
    }
  }
  return {b[0] / a[0][0], b[1] / a[1][1], b[2] / a[2][2]};
}
double dot(const Spectrum& a, const Spectrum& b) {
  double s = 0;
  for (int i = 0; i < kBands; ++i) s += a[i] * b[i];
  return s * kStep;
}
Spectrum blackbody(double kelvin) {
  auto f = [&](double nm) { return std::pow(nm * 1e-9, -5) / (std::exp(1.4387769e-2 / (nm * 1e-9 * kelvin)) - 1); };
  Spectrum s{};
  for (int i = 0; i < kBands; ++i) s[i] = f(380 + kStep * i) / f(560);
  return s;
}
double encode(double v) {
  if (v < 0) return 12.92 * v;
  return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
}
// Bradford-adapted D50 XYZ to linear sRGB (D65).
constexpr double kD50ToSrgb[3][3] = {{3.1338561, -1.6168667, -0.4906146},
                                     {-0.9787684, 1.9161415, 0.0334540},
                                     {0.0719453, -0.2289914, 1.4052427}};
}  // namespace

double transmission(double d) { return std::exp(-kLn10 * d); }

Engine::Engine(Profiles p) : p_(std::move(p)) {
  Spectrum grey = greyPatch();
  for (int i = 0; i < 3; ++i) {
    greyNorm_[i] = 1 / dot(grey, p_.filmSens[i]);
    paperNorm_[i] = 1 / dot(p_.lamp, p_.paperSens[0]);  // shared, so relative layer speeds count
  }
  yNorm_ = 1 / dot(p_.d50, p_.xyzbar[1]);
  for (int i = 0; i < 3; ++i) d50White_[i] = yNorm_ * dot(p_.d50, p_.xyzbar[i]);
  double top = 0;
  for (auto& c : p_.paperCurves) top = std::max(top, c.back());
  paperStep_ = top / (kPaperLevels - 1);
  paperTable_.resize(size_t(3) * kPaperLevels * kBands);
  for (int c = 0; c < 3; ++c)
    for (int k = 0; k < kPaperLevels; ++k)
      for (int w = 0; w < kBands; ++w)
        paperTable_[(size_t(c) * kPaperLevels + k) * kBands + w] = transmission(k * paperStep_ * p_.paperDye[c][w]);
  fit_ = fitLayers();
}
Vec Engine::balanceWhite() const {
  Spectrum s = blackbody(p_.balanceKelvin);
  double y = dot(s, p_.xyzbar[1]);
  return {dot(s, p_.xyzbar[0]) / y, 1, dot(s, p_.xyzbar[2]) / y};
}
// Least squares over smooth synthetic reflectances under several lights, weighted so that
// every patch counts by its relative error, then scaled so the balance white is exact.
LayerFit Engine::fitLayers() const {
  std::vector<Spectrum> lights{blackbody(2400), blackbody(2856), blackbody(p_.balanceKelvin), blackbody(5000), p_.d50}, patches;
  auto add = [&](auto f) {
    Spectrum s{};
    for (int i = 0; i < kBands; ++i) s[i] = f(380 + kStep * i);
    patches.push_back(s);
  };
  add([](double) { return 0.5; });
  for (double c = 420; c <= 700; c += 35)
    for (double width : {35.0, 70.0}) {
      add([=](double w) { return 0.08 + 0.7 * std::exp(-0.5 * std::pow((w - c) / width, 2)); });
      add([=](double w) { return 0.78 - 0.6 * std::exp(-0.5 * std::pow((w - c) / width, 2)); });
    }
  for (double c = 460; c <= 640; c += 30) add([=](double w) { return 0.08 + 0.75 / (1 + std::exp(-(w - c) / 15)); });
  const double yRef = dot(blackbody(p_.balanceKelvin), p_.xyzbar[1]);
  std::vector<std::pair<Vec3, Vec3>> pairs;  // XYZ, layer exposure
  for (auto& light : lights) {
    const double y = dot(light, p_.xyzbar[1]);
    for (auto& patch : patches) {
      Spectrum s{};
      for (int i = 0; i < kBands; ++i) s[i] = light[i] * patch[i] * yRef / y;
      pairs.push_back({{dot(s, p_.xyzbar[0]) / yRef, dot(s, p_.xyzbar[1]) / yRef, dot(s, p_.xyzbar[2]) / yRef}, layerExposure(s)});
    }
  }
  LayerFit f;
  const Vec white = balanceWhite();
  for (int row = 0; row < 3; ++row) {
    Mat3 a{};
    Vec3 b{};
    for (auto& [x, h] : pairs)
      for (int i = 0; i < 3; ++i) {
        b[i] += x[i] / h[row];
        for (int j = 0; j < 3; ++j) a[i][j] += x[i] * x[j] / (h[row] * h[row]);
      }
    f.matrix[row] = solve(a, b);
    double got = f.matrix[row][0] * white[0] + f.matrix[row][1] * white[1] + f.matrix[row][2] * white[2];
    for (double& v : f.matrix[row]) v *= 1 / 0.18 / got;
  }
  double sum = 0;
  for (auto& [x, h] : pairs) {
    Vec3 got = multiply(f.matrix, x);
    for (int i = 0; i < 3; ++i) {
      double e = std::abs(std::log2(std::max(got[i], 1e-6) / h[i]));
      sum += e * e, f.worstStops = std::max(f.worstStops, e);
    }
  }
  f.rmsStops = std::sqrt(sum / (3 * pairs.size()));
  return f;
}
Engine::Engine(Profiles p, Calibration c) : Engine(std::move(p)) { cal_ = c; }

Spectrum Engine::greyPatch() const {
  Spectrum s = blackbody(p_.balanceKelvin);
  for (double& v : s) v *= 0.18;
  return s;
}
Vec3 Engine::layerExposure(const Spectrum& scene) const {
  Vec3 h{};
  for (int i = 0; i < 3; ++i) h[i] = greyNorm_[i] * dot(scene, p_.filmSens[i]);
  return h;
}
Vec3 Engine::develop(const Vec3& h, double ev, const std::string& process) const {
  auto it = p_.presets.find(process);
  if (it == p_.presets.end()) throw std::runtime_error("Unknown process: " + process);
  const double gain = std::exp2(ev);
  Vec3 a{};
  for (int i = 0; i < 3; ++i)
    a[i] = it->second.fogDye[i] + it->second.curves[i](std::log10(std::max(h[i] * gain, kFloor)));
  return a;
}
double Engine::negativeDensity(const Vec3& a, int channel) const {
  const Spectrum& dye = p_.filmDye[channel];
  int peak = int(std::max_element(dye.begin(), dye.end()) - dye.begin());
  double d = p_.filmBase[peak];
  for (int i = 0; i < 3; ++i) d += a[i] * p_.filmDye[i][peak];
  return d;
}
Vec3 Engine::reflect(const Vec3& a) const {
  Vec3 xyz{};
  for (int w = 0; w < kBands; ++w) {
    double d = p_.paperBase[w] + a[0] * p_.paperDye[0][w] + a[1] * p_.paperDye[1][w] + a[2] * p_.paperDye[2][w];
    double light = p_.d50[w] * transmission(d);
    for (int i = 0; i < 3; ++i) xyz[i] += light * p_.xyzbar[i][w];
  }
  for (double& v : xyz) v *= yNorm_ * kStep;
  return xyz;
}
PrintTrace Engine::printAbsolute(const Vec3& a, double log10E, const Vec3& cmy) const {
  Vec3 h{};
  for (int w = 0; w < kBands; ++w) {
    double d = p_.filmBase[w];
    for (int i = 0; i < 3; ++i) d += a[i] * p_.filmDye[i][w] + cmy[i] * p_.filters[i][w];
    double light = p_.lamp[w] * transmission(d);
    for (int i = 0; i < 3; ++i) h[i] += light * p_.paperSens[i][w];
  }
  PrintTrace t;
  for (int i = 0; i < 3; ++i) {
    t.logH[i] = log10E + std::log10(std::max(h[i] * kStep * paperNorm_[i], 1e-30));
    t.dye[i] = p_.paperCurves[i](t.logH[i]);
  }
  t.xyz = reflect(t.dye);
  return t;
}
Vec3 Engine::printXYZ(const Vec3& a, double ev, const Vec3& cmy) const { return trace(a, ev, cmy).xyz; }
PrintTrace Engine::trace(const Vec3& a, double ev, const Vec3& cmy) const {
  Vec3 f{};
  for (int i = 0; i < 3; ++i) f[i] = cal_.filterCMY[i] + cmy[i];
  return printAbsolute(a, cal_.exposureLog10 + ev * std::log10(2.0), f);
}

Calibration Engine::calibrate(const Profiles& profiles) {
  Engine e{profiles};
  Calibration c;
  c.paperWhiteXYZ = e.reflect({e.p_.paperCurves[0].front(), e.p_.paperCurves[1].front(), e.p_.paperCurves[2].front()});
  c.paperBlackXYZ = e.reflect({e.p_.paperCurves[0].back(), e.p_.paperCurves[1].back(), e.p_.paperCurves[2].back()});
  c.maxDensity = std::log10(c.paperWhiteXYZ[1] / c.paperBlackXYZ[1]);
  const Vec3 grey = e.develop({1, 1, 1}, 0, "normal");

  // Unknowns: log exposure, magenta, yellow. Cyan stays at zero because three filters
  // plus exposure would leave neutral density undetermined.
  auto error = [&](const Vec3& u) {
    Vec3 xyz = e.printAbsolute(grey, u[0], {0, u[1], u[2]}).xyz, r{};
    for (int i = 0; i < 3; ++i) r[i] = std::log(xyz[i] / (0.18 * c.paperWhiteXYZ[i]));
    return r;
  };
  auto size = [](const Vec3& r) { return std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]); };
  Vec3 u{0, 0.5, 0.5};
  double best = 1e30;
  for (double x = -1; x <= 5; x += 0.1)  // coarse start on the sloping part of the paper curves
    for (double m = 0; m <= 1.5; m += 0.25)
      for (double y = 0; y <= 1.5; y += 0.25)
        if (double s = size(error({x, m, y})); s < best) best = s, u = {x, m, y};
  for (int iter = 0; iter < 60 && best > 1e-12; ++iter) {
    Vec3 r = error(u);
    Mat3 jac{};
    for (int k = 0; k < 3; ++k) {
      Vec3 v = u;
      v[k] += 1e-5;
      Vec3 q = error(v);
      for (int i = 0; i < 3; ++i) jac[i][k] = (q[i] - r[i]) / 1e-5;
    }
    Vec3 step = solve(jac, r);
    double t = 1;
    for (; t > 1e-4; t /= 2) {
      Vec3 v{u[0] - t * step[0], u[1] - t * step[1], u[2] - t * step[2]};
      if (double s = size(error(v)); s < best) {
        u = v, best = s;
        break;
      }
    }
    if (t <= 1e-4) break;
  }
  if (best > 1e-6) throw std::runtime_error("print calibration did not converge");
  if (u[1] < 0 || u[2] < 0) throw std::runtime_error("print calibration needs negative filtration");
  c.exposureLog10 = u[0];
  c.filterCMY = {0, u[1], u[2]};
  c.residual = best;
  return c;
}

Vec3 Engine::display(const Vec3& xyz, Display mode) const {
  Vec3 rgb = displayUnclamped(xyz, mode);
  for (double& v : rgb) v = std::clamp(v, 0.0, 1.0);
  return rgb;
}
Vec3 Engine::displayUnclamped(const Vec3& xyz, Display mode) const {
  Vec3 v = xyz;
  if (mode == Display::Optimised) {
    // Black is removed by luminance, as light of the paper white's colour. Subtracting the
    // paper black's own colour would tint a neutral mid-grey.
    const double k = cal_.paperBlackXYZ[1] / cal_.paperWhiteXYZ[1];
    for (int i = 0; i < 3; ++i) v[i] = (xyz[i] / cal_.paperWhiteXYZ[i] - k) / (1 - k) * d50White_[i];
  }
  Vec3 rgb{};
  for (int i = 0; i < 3; ++i)
    rgb[i] = encode(kD50ToSrgb[i][0] * v[0] + kD50ToSrgb[i][1] * v[1] + kD50ToSrgb[i][2] * v[2]);
  return rgb;
}

PrintTransform Engine::printTransform(double ev, const Vec3& cmy, Display mode, const std::string& process, int n) const {
  const Preset& preset = p_.presets.at(process);
  PrintTransform t;
  t.n = n;
  t.grid.resize(size_t(n) * n * n * 3 + 1);
  std::vector<double> film(size_t(3) * n * kBands);
  for (int c = 0; c < 3; ++c) {
    t.low[c] = preset.fogDye[c] + preset.curves[c].front();
    const double span = preset.curves[c].back() - preset.curves[c].front();
    t.scale[c] = (n - 1) / span;
    for (int k = 0; k < n; ++k)
      for (int w = 0; w < kBands; ++w) film[(size_t(c) * n + k) * kBands + w] = transmission((t.low[c] + span * k / (n - 1)) * p_.filmDye[c][w]);
  }
  Spectrum light{}, paper{};
  for (int w = 0; w < kBands; ++w) {
    double d = p_.filmBase[w];
    for (int i = 0; i < 3; ++i) d += (cal_.filterCMY[i] + cmy[i]) * p_.filters[i][w];
    light[w] = p_.lamp[w] * transmission(d) * kStep;
    paper[w] = p_.d50[w] * transmission(p_.paperBase[w]) * yNorm_ * kStep;
  }
  const double log10E = cal_.exposureLog10 + ev * std::log10(2.0);
  size_t at = 0;
  for (int r = 0; r < n; ++r)
    for (int g = 0; g < n; ++g)
      for (int b = 0; b < n; ++b, at += 3) {
        const double *fr = &film[size_t(r) * kBands], *fg = &film[(size_t(n) + g) * kBands], *fb = &film[(size_t(2) * n + b) * kBands];
        double h[3]{};
        for (int w = 0; w < kBands; ++w) {
          const double v = light[w] * fr[w] * fg[w] * fb[w];
          h[0] += v * p_.paperSens[0][w], h[1] += v * p_.paperSens[1][w], h[2] += v * p_.paperSens[2][w];
        }
        const double* lo[3];
        double mix[3];
        for (int c = 0; c < 3; ++c) {
          double k = p_.paperCurves[c](log10E + std::log10(std::max(h[c] * paperNorm_[c], 1e-30))) / paperStep_;
          int i = std::min(int(k), kPaperLevels - 2);
          mix[c] = k - i;
          lo[c] = &paperTable_[(size_t(c) * kPaperLevels + i) * kBands];
        }
        Vec3 xyz{};
        for (int w = 0; w < kBands; ++w) {
          double v = paper[w];
          for (int c = 0; c < 3; ++c) v *= lo[c][w] + mix[c] * (lo[c][w + kBands] - lo[c][w]);
          xyz[0] += v * p_.xyzbar[0][w], xyz[1] += v * p_.xyzbar[1][w], xyz[2] += v * p_.xyzbar[2][w];
        }
        const Vec3 rgb = displayUnclamped(xyz, mode);
        for (int c = 0; c < 3; ++c) t.grid[at + c] = float(rgb[c]);
      }
  return t;
}
Vec3 Engine::lightTable(const Vec3& a) const {
  Vec3 xyz{};
  for (int w = 0; w < kBands; ++w) {
    double d = p_.filmBase[w];
    for (int i = 0; i < 3; ++i) d += a[i] * p_.filmDye[i][w];
    const double light = p_.d50[w] * transmission(d);
    for (int i = 0; i < 3; ++i) xyz[i] += light * p_.xyzbar[i][w];
  }
  for (double& v : xyz) v *= yNorm_ * kStep;
  return xyz;
}
PrintTransform Engine::lightTableTransform(const std::string& process, int n) const {
  const Preset& preset = p_.presets.at(process);
  PrintTransform t;
  t.n = n;
  t.grid.resize(size_t(n) * n * n * 3 + 1);
  Vec3 step{};
  for (int c = 0; c < 3; ++c) {
    t.low[c] = preset.fogDye[c] + preset.curves[c].front();
    step[c] = (preset.curves[c].back() - preset.curves[c].front()) / (n - 1);
    t.scale[c] = 1 / step[c];
  }
  size_t at = 0;
  for (int r = 0; r < n; ++r)
    for (int g = 0; g < n; ++g)
      for (int b = 0; b < n; ++b)
        for (double v : displayUnclamped(lightTable({t.low[0] + r * step[0], t.low[1] + g * step[1], t.low[2] + b * step[2]}), Display::Proof)) t.grid[at++] = float(v);
  return t;
}
namespace {
// Three colours at once and without jumps: grain makes the values of neighbours unpredictable.
typedef float Four __attribute__((vector_size(16)));
typedef int32_t Whole __attribute__((vector_size(16)));
Four all(float v) { return Four{v, v, v, v}; }
Four within(Four v, Four most) {
  const Four zero{};
  v = v < zero ? zero : v;
  return v > most ? most : v;
}
struct Lookup {
  const float* grid;
  Four low, scale, end, last;
  size_t dr, dg;
  explicit Lookup(const PrintTransform& t)
      : grid(t.grid.data()), low{float(t.low[0]), float(t.low[1]), float(t.low[2]), 0}, scale{float(t.scale[0]), float(t.scale[1]), float(t.scale[2]), 0},
        end(all(float(t.n - 1))), last(all(float(t.n - 2))), dr(size_t(t.n) * t.n * 3), dg(size_t(t.n) * 3) {}
  static Four load(const float* p) {
    Four v;
    std::memcpy(&v, p, sizeof v);  // the fourth value is not used; `grid` has one to spare at its end
    return v;
  }
  Four operator()(Four dyes) const {
    const Four v = within((dyes - low) * scale, end);
    const Whole cell = __builtin_convertvector(within(v, last), Whole);
    const Four f = v - __builtin_convertvector(cell, Four);
    const Four fr = all(f[0]), fg = all(f[1]), fb = all(f[2]);
    const float* p = grid + size_t(cell[0]) * dr + size_t(cell[1]) * dg + size_t(cell[2]) * 3;
    auto along = [&](const float* q) {
      const Four a = load(q);
      return a + fb * (load(q + 3) - a);
    };
    Four a = along(p), d = along(p + dr);
    a += fg * (along(p + dg) - a), d += fg * (along(p + dr + dg) - d);
    return within(a + fr * (d - a), all(1));
  }
};
}  // namespace
void PrintTransform::apply(const float* dyes, float* rgb) const {
  const Four out = Lookup(*this)(Four{dyes[0], dyes[1], dyes[2], 0});
  for (int c = 0; c < 3; ++c) rgb[c] = out[c];
}
void PrintTransform::apply(const float* dyes, uint8_t* rgba, int width, int height) const {
  const Lookup look(*this);
  typedef uint32_t Bits __attribute__((vector_size(16)));
  const uint32_t across = ditherAt(1, 0, 0);
  const Bits step{across, across, across, across};
  for (int y = 0; y < height; ++y) {
    Bits at{ditherAt(0, y, 0), ditherAt(0, y, 1), ditherAt(0, y, 2), 0};
    for (int x = 0; x < width; ++x, dyes += 3, rgba += 4, at += step) {
      const Four in = x + 1 < width || y + 1 < height ? Lookup::load(dyes) : Four{dyes[0], dyes[1], dyes[2], 0};
      const Four amount = __builtin_convertvector((Whole)(at >> 16), Four) * all(kDitherUnit);
      const Whole v = __builtin_convertvector(look(in) * all(255) + amount, Whole);
      const uint32_t packed = uint32_t(v[0]) | uint32_t(v[1]) << 8 | uint32_t(v[2]) << 16 | 0xff000000u;
      std::memcpy(rgba, &packed, 4);
    }
  }
}

Json wedge(const Engine& e, const std::string& process) {
  Json rows = Json::array();
  const Vec3 grey = e.layerExposure(e.greyPatch());
  for (int i = -16; i <= 16; ++i) {
    double ev = i / 2.0;
    Vec3 dyes = e.develop(grey, ev, process);
    Vec3 xyz = e.printXYZ(dyes, 0, {0, 0, 0});
    rows.push_back({{"ev", ev},
                    {"exposure", grey[1] * std::exp2(ev)},
                    {"negativeDensity", {e.negativeDensity(dyes, 0), e.negativeDensity(dyes, 1), e.negativeDensity(dyes, 2)}},
                    {"printY", xyz[1]},
                    {"optimised", e.display(xyz, Display::Optimised)},
                    {"proof", e.display(xyz, Display::Proof)}});
  }
  return rows;
}

}  // namespace darkroom
