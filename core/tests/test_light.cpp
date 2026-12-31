// Usage: test_light PROFILE_DIR
// How well layer exposures follow from tristimulus values, on lights and surfaces nothing was fitted to.
#include <chrono>
#include <cmath>
#include <functional>

#include "check.hpp"
#include "files.hpp"
#include "light.hpp"
using namespace darkroom;
using Shape = std::function<double(double)>;
static Shape peak(double centre, double width) { return [=](double w) { return std::exp(-0.5 * std::pow((w - centre) / width, 2)); }; }
static Shape lines(std::vector<std::pair<double, double>> l) {
  return [=](double w) {
    double s = 0.002;
    for (auto& [at, height] : l) s += height * std::exp(-0.5 * std::pow((w - at) / 3, 2));
    return s;
  };
}
static Spectrum sample(const Shape& f) {
  Spectrum s;
  for (int i = 0; i < kBands; ++i) s[i] = f(380 + kStep * i);
  return s;
}
static double planck(double nm, double kelvin) { return std::pow(nm / 560, -5) / (std::exp(1.4387769e7 / (nm * kelvin)) - 1) * (std::exp(1.4387769e7 / (560 * kelvin)) - 1); }
static Vec3 lab(const Vec3& rgb) {
  double l[3];
  for (int i = 0; i < 3; ++i) l[i] = rgb[i] <= 0.04045 ? rgb[i] / 12.92 : std::pow((rgb[i] + 0.055) / 1.055, 2.4);
  auto f = [](double t) { return t > 0.008856 ? std::cbrt(t) : 7.787 * t + 16 / 116.0; };
  const double x = f((0.4124 * l[0] + 0.3576 * l[1] + 0.1805 * l[2]) / 0.9505), y = f(0.2126 * l[0] + 0.7152 * l[1] + 0.0722 * l[2]), z = f((0.0193 * l[0] + 0.1192 * l[1] + 0.9505 * l[2]) / 1.089);
  return {116 * y - 16, 500 * (x - y), 200 * (y - z)};
}

int main(int argc, char** argv) {
  const Files files = readProfileDir(argc > 1 ? argv[1] : "profiles");
  const Engine e(loadProfiles(files, true), calibrationFromJson(files.at("print-calibration.json")));
  const auto start = std::chrono::steady_clock::now();
  const SpectralLight light(e);
  std::printf("table built in %.2f s\n", std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count());

  auto values = [&](const Spectrum& s) {
    Vec3 v{};
    for (int c = 0; c < 3; ++c)
      for (int i = 0; i < kBands; ++i) v[c] += s[i] * e.profiles().xyzbar[c][i];
    return v;
  };
  const double white = values(sample([](double w) { return planck(w, 3200); }))[1];
  auto print = [&](const Vec3& h) { return lab(e.display(e.printXYZ(e.develop(h, 0, "normal"), 0, {0, 0, 0}), Display::Optimised)); };

  struct Set { const char* name; std::vector<Shape> spectra; double limit; };
  std::vector<Set> sets{{"surfaces under four lights", {}, 6.5}, {"single-colour LEDs", {}, 18}, {"mixed LEDs", {}, 14}, {"discharge lamps", {}, 21}, {"white lamps", {}, 14}};
  for (double kelvin : {2400.0, 3200.0, 5000.0, 6500.0}) {
    auto lit = [&](Shape g) { sets[0].spectra.push_back([=](double w) { return planck(w, kelvin) * g(w); }); };
    for (double c = 440; c <= 680; c += 40)
      lit([=](double w) { return 0.05 + 0.6 * peak(c, 45)(w); }), lit([=](double w) { return 0.7 - 0.55 * peak(c, 45)(w); });
    for (double c : {500.0, 560.0, 590.0, 610.0}) lit([=](double w) { return 0.04 + 0.7 / (1 + std::exp(-(w - c) / 12)); });
    for (auto [low, high] : {std::pair{0.22, 0.4}, {0.12, 0.25}, {0.04, 0.12}}) lit([=](double w) { return low + high / (1 + std::exp(-(w - 595) / 25)); });  // skin
  }
  for (double c : {455.0, 470.0, 505.0, 525.0, 595.0, 620.0, 635.0, 660.0}) sets[1].spectra.push_back(peak(c, c < 500 ? 10 : c < 560 ? 15 : 8));
  for (double red : {0.3, 1.0, 3.0}) sets[2].spectra.push_back([=](double w) { return peak(465, 10)(w) + red * peak(632, 8)(w); });    // violet to pink signs
  sets[2].spectra.push_back([](double w) { return peak(465, 10)(w) + peak(525, 15)(w); });
  sets[2].spectra.push_back([](double w) { return peak(632, 8)(w) + peak(525, 15)(w); });
  sets[3].spectra = {lines({{585, 0.3}, {614, 0.7}, {640, 1}, {650, 0.5}, {667, 0.4}, {703, 0.6}, {725, 0.2}}), lines({{589, 1}}), lines({{405, 0.4}, {436, 0.8}, {546, 1}, {578, 0.8}}), lines({{420, 0.6}, {436, 1}, {470, 0.2}, {546, 0.5}})};
  for (auto [blue, centre] : {std::pair{1.0, 560.0}, {0.6, 580.0}, {0.35, 600.0}}) sets[4].spectra.push_back([=](double w) { return blue * peak(450, 10)(w) + peak(centre, 55)(w); });
  sets[4].spectra.push_back(lines({{436, 0.5}, {488, 0.2}, {546, 1}, {585, 0.2}, {611, 1.1}}));

  for (auto& set : sets) {
    double matrix = 0, spectral = 0, worst = 0;
    int n = 0;
    for (auto& f : set.spectra)
      for (double ev : {-1.0, 0.0, 2.0}) {
        Spectrum s = sample(f);
        Vec3 v = values(s);
        const double scale = 0.18 * std::exp2(ev) * white / v[1];
        for (double& x : s) x *= scale;
        for (double& x : v) x *= scale / white;
        const float xyz[3] = {float(v[0]), float(v[1]), float(v[2])};
        float h[3];
        light.apply(xyz, h);
        const Vec3 want = print(e.layerExposure(s)), old = print(multiply(e.layerFit().matrix, v)), got = print({h[0], h[1], h[2]});
        auto distance = [&](const Vec3& a) { return std::sqrt(std::pow(a[0] - want[0], 2) + std::pow(a[1] - want[1], 2) + std::pow(a[2] - want[2], 2)); };
        matrix += distance(old), spectral += distance(got), worst = std::max(worst, distance(got)), ++n;
      }
    std::printf("%-28s print error, matrix %5.1f, spectral %5.1f (worst %.1f)\n", set.name, matrix / n, spectral / n, worst);
    CHECK(spectral / n < set.limit, "%g", spectral / n);
    CHECK(spectral <= 1.15 * matrix);  // never clearly worse than the plain matrix
  }

  // White is exact, brightness only scales, and any input gives a finite, nonnegative answer.
  const Vec w = e.balanceWhite();
  for (float level : {1e-4f, 0.18f, 50.f}) {
    const float xyz[3] = {float(w[0]) * level, level, float(w[2]) * level};
    float h[3];
    CHECK(light.apply(xyz, h));
    for (float v : h) CHECK(std::abs(v * 0.18f / level - 1) < 2e-3f, "%g", v * 0.18f / level);
  }
  float jump = 0;
  for (float x = -1; x <= 2; x += 0.03f)
    for (float y = -1; y <= 2; y += 0.03f) {
      const float a[3] = {x, y, 1 - x - y}, b[3] = {x + 0.001f, y, 0.999f - x - y};
      float ha[3], hb[3];
      light.apply(a, ha), light.apply(b, hb);
      for (int c = 0; c < 3; ++c) {
        CHECK(std::isfinite(ha[c]) && ha[c] >= 0);
        jump = std::max(jump, std::abs(ha[c] - hb[c]));
      }
    }
  std::printf("largest change for 0.001 in chromaticity: %.2f\n", jump);
  const float dark[3] = {-0.01f, -0.02f, 0.01f};
  float h[3];
  CHECK(!light.apply(dark, h) && h[0] == 0 && h[1] == 0 && h[2] == 0);
  return report();
}
