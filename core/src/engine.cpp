#include "engine.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <stdexcept>

namespace darkroom {
namespace {
constexpr double kLn10 = 2.302585092994045684;
constexpr double kFloor = 1e-6;  // relative exposure floor before the logarithm

using Mat3 = std::array<Vec3, 3>;
Vec3 mul(const Mat3& m, const Vec3& v) {
  Vec3 r{};
  for (int i = 0; i < 3; ++i) r[i] = m[i][0] * v[0] + m[i][1] * v[1] + m[i][2] * v[2];
  return r;
}
Vec3 solve(Mat3 a, Vec3 b) {  // Gaussian elimination with pivoting
  for (int c = 0; c < 3; ++c) {
    int p = c;
    for (int r = c + 1; r < 3; ++r)
      if (std::abs(a[r][c]) > std::abs(a[p][c])) p = r;
    if (std::abs(a[p][c]) < 1e-14) throw std::runtime_error("print calibration is singular");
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
  v = std::clamp(v, 0.0, 1.0);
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
Vec3 Engine::printAbsolute(const Vec3& a, double log10E, const Vec3& cmy) const {
  Vec3 h{};
  for (int w = 0; w < kBands; ++w) {
    double d = p_.filmBase[w];
    for (int i = 0; i < 3; ++i) d += a[i] * p_.filmDye[i][w] + cmy[i] * p_.filters[i][w];
    double light = p_.lamp[w] * transmission(d);
    for (int i = 0; i < 3; ++i) h[i] += light * p_.paperSens[i][w];
  }
  Vec3 dye{};
  for (int i = 0; i < 3; ++i) dye[i] = p_.paperCurves[i](log10E + std::log10(std::max(h[i] * kStep * paperNorm_[i], 1e-30)));
  return reflect(dye);
}
Vec3 Engine::printXYZ(const Vec3& a, double ev, const Vec3& cmy) const {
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
    Vec3 xyz = e.printAbsolute(grey, u[0], {0, u[1], u[2]}), r{};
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

FrameStats renderSyntheticFrame(const Engine& e, int width, int height) {
  using Clock = std::chrono::steady_clock;
  const auto start = Clock::now();
  const size_t n = size_t(width) * height;
  std::vector<uint16_t> raw(n, 1);
  std::vector<float> scene(3 * n), scattered(3 * n), negative(3 * n);
  std::vector<uint16_t> output(3 * n);
  FrameStats s;
  s.bufferBytes = raw.size() * 2 + (scene.size() + scattered.size() + negative.size()) * 4 + output.size() * 2;
  for (int y = 0; y < height; ++y)
    for (int x = 0; x < width; ++x) {
      size_t p = 3 * (size_t(y) * width + x);
      float ev = -7.f + 12.f * x / width, tint = float(y) / height;
      float v = std::exp2(ev);
      scene[p] = v * (0.6f + 0.8f * tint), scene[p + 1] = v, scene[p + 2] = v * (1.4f - 0.8f * tint);
    }
  std::copy(scene.begin(), scene.end(), scattered.begin());
  for (int ty = 0; ty < height; ty += 256)
    for (int tx = 0; tx < width; tx += 256) {
      for (int y = ty; y < std::min(ty + 256, height); ++y)
        for (int x = tx; x < std::min(tx + 256, width); ++x) {
          size_t p = 3 * (size_t(y) * width + x);
          Vec3 a = e.develop({scattered[p], scattered[p + 1], scattered[p + 2]}, 0, "normal");
          for (int i = 0; i < 3; ++i) negative[p + i] = float(a[i]);
          Vec3 rgb = e.display(e.printXYZ(a, 0, {0, 0, 0}), Display::Optimised);
          for (int i = 0; i < 3; ++i) output[p + i] = uint16_t(std::lround(rgb[i] * 65535));
        }
      if (++s.tiles == 1) s.tileSeconds = std::chrono::duration<double>(Clock::now() - start).count();
    }
  for (size_t i = 0; i < output.size(); i += 997) s.checksum += output[i];
  s.checksum += raw[n / 2];
  s.seconds = std::chrono::duration<double>(Clock::now() - start).count();
  return s;
}
}  // namespace darkroom
