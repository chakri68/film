// Usage: test_grain PROFILE_DIR
#include <algorithm>
#include <atomic>
#include <cmath>
#include <chrono>
#include <complex>
#include <thread>

#include "check.hpp"
#include "darkroom.hpp"
#include "files.hpp"
using namespace darkroom;

static const char* kProcesses[] = {"pull-one", "normal", "push-one"};
static Json recipe() {
  return Json::parse(R"({"schemaVersion":1,"source":{"balance":"tungsten"},"reconstruction":{"highlights":"measured","maxExtensionEV":3},
    "fit":"contain","stock":"night-500t@1","exposureEV":0,"process":"normal",
    "print":{"paper":"colour-paper@1","enlarger":"enlarger@1","calibration":"print-calibration@1","exposureEV":0,"filterCMY":[0,0,0],"view":"D50"},
    "render":{"display":"display-optimised"}})");
}
static LightPlane uniform(double logH) {
  LightPlane l;
  l.width = l.height = 1, l.pitch = 1e6;
  l.logH = {float(logH)};
  return l;
}
static DyePlane plane(int side, double cell, double x0 = 0, double y0 = 0) {
  DyePlane d;
  d.width = d.height = side, d.cell = cell, d.x0 = x0, d.y0 = y0;
  d.dye.assign(size_t(side) * side, 0);
  return d;
}
template <class F>
static void parallel(int n, F f) {
  std::atomic<int> next{0};
  std::vector<std::thread> t;
  for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency()); ++i)
    t.emplace_back([&] { for (int k; (k = next++) < n;) f(k); });
  for (auto& x : t) x.join();
}
// Power of a square field by frequency, in both directions: value at k cycles per field, scaled so that white noise gives variance x cell area.
static std::vector<double> power(const DyePlane& d) {
  const int n = d.width;
  double mean = 0;
  for (float v : d.dye) mean += v / (double(n) * n);
  std::vector<std::complex<double>> a(size_t(n) * n);
  for (size_t i = 0; i < a.size(); ++i) a[i] = d.dye[i] - mean;
  auto transform = [n](std::complex<double>* x, size_t step) {
    for (int i = 1, j = 0; i < n; ++i) {
      int bit = n >> 1;
      for (; j & bit; bit >>= 1) j ^= bit;
      j ^= bit;
      if (i < j) std::swap(x[i * step], x[j * step]);
    }
    for (int len = 2; len <= n; len *= 2)
      for (int k = 0; k < len / 2; ++k) {
        const auto turn = std::polar(1.0, -2 * M_PI * k / len);
        for (int i = k; i < n; i += len) {
          const auto u = x[i * step], v = x[(i + len / 2) * step] * turn;
          x[i * step] = u + v, x[(i + len / 2) * step] = u - v;
        }
      }
  };
  for (int y = 0; y < n; ++y) transform(&a[size_t(y) * n], 1);
  for (int x = 0; x < n; ++x) transform(&a[x], n);
  std::vector<double> out(a.size());
  for (size_t i = 0; i < a.size(); ++i) out[i] = std::norm(a[i]) * d.cell * d.cell / (double(n) * n);
  return out;
}
static void renderAll(Darkroom& d) { parallel(d.referenceTiles(), [&](int i) { d.renderReferenceTile(i); }); }

int main(int argc, char** argv) {
  const Files files = readProfileDir(argc > 1 ? argv[1] : "profiles");
  const Engine e(loadProfiles(files, true), calibrationFromJson(files.at("print-calibration.json")));
  Darkroom base(e);
  const GrainModel& m = base.grain();
  auto scaleOf = [&](const char* process) { return e.profiles().presets.at(process).cloudScale; };

  // --- the average over many grains follows every characteristic curve
  std::printf("grain fit: worst %.4f dye amount from the curves\n", m.worstError());
  CHECK(m.worstError() < 0.02);
  for (auto& layer : m.layers)
    for (auto& g : layer)
      CHECK(g.develops.at("pull-one") <= g.develops.at("normal") && g.develops.at("normal") <= g.develops.at("push-one") && g.develops.at("push-one") < 1);

  // --- grain is strongest in the shadows and evens out towards the lights, as in published curves of colour negative film
  auto rough = [&](int c, double stop, const char* process = "normal") { return std::sqrt(m.variance(c, stop * std::log10(2.0), process)); };
  for (int c = 0; c < 3; ++c) {
    CHECK(rough(c, -3) > 1.1 * rough(c, 0) && rough(c, -3) > rough(c, -6), "layer %d: %g at -3, %g at 0", c, rough(c, -3), rough(c, 0));
    CHECK(rough(c, -1) > 1.02 * rough(c, 0) && rough(c, 3) < 0.95 * rough(c, 0), "layer %d: %g %g %g", c, rough(c, -1), rough(c, 0), rough(c, 3));
  }
  // --- the decisive comparison: a stop under and pushed, and a stop under and printed lighter, against normal, all
  // matched at mid grey. They must differ in tone and grain, not only in brightness.
  {
    struct Way { double ev; const char* process; double print; };
    auto tone = [&](const Way& w, double stop) {  // lightness of a grey
      const double g = std::exp2(stop), y = e.printXYZ(e.develop({g, g, g}, w.ev, w.process), w.print, {0, 0, 0})[1] / e.calibration().paperWhiteXYZ[1];
      return y > 0.008856 ? 116 * std::cbrt(y) - 16 : 903.3 * y;
    };
    auto matched = [&](double ev, const char* process) {
      double lo = -3, hi = 3;
      for (int i = 0; i < 40; ++i) (tone({ev, process, (lo + hi) / 2}, 0) > tone({0, "normal", 0}, 0) ? lo : hi) = (lo + hi) / 2;
      return Way{ev, process, lo};
    };
    const Way normal{0, "normal", 0}, push = matched(-1, "push-one"), print = matched(-1, "normal");
    auto slope = [&](const Way& w) { return tone(w, 0.5) - tone(w, -0.5); };
    auto grain = [&](const Way& w) { return rough(1, w.ev, w.process) * slope(w) / (rough(1, w.ev + 0.5, w.process) > 0 ? e.develop({1, 1, 1}, w.ev + 0.5, w.process)[1] - e.develop({1, 1, 1}, w.ev - 0.5, w.process)[1] : 1); };
    std::printf("matched at mid grey, normal / pushed / printed lighter: contrast %.1f %.1f %.1f, black at -5 stops %.1f %.1f %.1f, grain %.2f %.2f %.2f\n", slope(normal), slope(push), slope(print),
                tone(normal, -5), tone(push, -5), tone(print, -5), grain(normal), grain(push), grain(print));
    CHECK(slope(push) > 1.1 * slope(normal) && tone(push, -3) < tone(normal, -3) - 2 && tone(push, 2) > tone(normal, 2) + 2);
    CHECK(std::abs(slope(print) / slope(normal) - 1) < 0.02 && tone(print, -5) > tone(normal, -5) + 2);
    CHECK(grain(push) > grain(print) && grain(print) > 1.02 * grain(normal));
  }

  auto begun = std::chrono::steady_clock::now();
  auto lap = [&](const char* what) {
    const auto now = std::chrono::steady_clock::now();
    std::printf("  [%s took %.1f s]\n", what, std::chrono::duration<double>(now - begun).count());
    begun = now;
  };
  // --- uniform fields: five exposures, eight seeds
  const double levels[] = {-1.2, -0.5, 0, 0.8, 1.6};
  constexpr int kSide = 40, kSeeds = 8;
  constexpr double kCell = 16;  // equal to the generator cell, where a visible lattice would be worst
  for (const char* process : kProcesses)
    for (double level : levels) {
      std::vector<DyePlane> out(3 * kSeeds, plane(kSide, kCell));
      parallel(3 * kSeeds, [&](int i) { depositGrains(m, process, scaleOf(process), i % 3, 100 + i / 3, uniform(level), out[i]); });
      const double n = double(kSide) * kSide * kSeeds;
      double mean[3]{}, var[3]{}, cross = 0, lag[3]{};
      for (int c = 0; c < 3; ++c) {
        for (int s = 0; s < kSeeds; ++s)
          for (float v : out[3 * s + c].dye) mean[c] += v / n;
        for (int s = 0; s < kSeeds; ++s) {
          auto& d = out[3 * s + c].dye;
          for (size_t i = 0; i < d.size(); ++i) {
            var[c] += (d[i] - mean[c]) * (d[i] - mean[c]) / n;
            if (i + 4 < d.size()) lag[c] += (d[i] - mean[c]) * (d[i + 4] - mean[c]) / n;
          }
        }
        const double want = m.mean(c, level, process), spread = m.variance(c, level, process) / (kCell * kCell);
        CHECK(std::abs(mean[c] - want) < 0.005, "%s %g layer %d mean %g want %g", process, level, c, mean[c], want);
        CHECK(var[c] <= 1.05 * spread && var[c] > 0.75 * spread, "%s %g layer %d variance %g model %g", process, level, c, var[c], spread);
        CHECK(std::abs(lag[c]) < 0.03 * var[c] + 1e-12, "%s %g layer %d repeats: %g of %g", process, level, c, lag[c], var[c]);
      }
      for (int s = 0; s < kSeeds; ++s)
        for (size_t i = 0; i < out[0].dye.size(); ++i) cross += (out[3 * s].dye[i] - mean[0]) * (out[3 * s + 1].dye[i] - mean[1]) / n;
      CHECK(std::abs(cross) < 0.03 * std::sqrt(var[0] * var[1]) + 1e-12);
      if (level == 0) std::printf("%-8s mid grey: dye %.3f %.3f %.3f, rms through a 48 um circle %.4f %.4f %.4f\n", process, mean[0], mean[1], mean[2],
                                  std::sqrt(m.variance(0, 0, process) / 1809.6), std::sqrt(m.variance(1, 0, process) / 1809.6), std::sqrt(m.variance(2, 0, process) / 1809.6));
    }

  lap("fields");
  // --- the pattern's spectrum: coarse detail as strong as the model says, finer detail only falling away, and no
  // trace of the 16 um generator cells. Normal, push at the same exposure, and push at the same density.
  {
    constexpr int kN = 256, kFields = 24, kLattice = 32;  // 2 um cells, so 32 cycles per field are 16 um
    double same[3];
    for (int c = 0; c < 3; ++c) {
      double lo = -3, hi = 3;
      for (int i = 0; i < 50; ++i) (m.mean(c, (lo + hi) / 2, "push-one") < m.mean(c, 0, "normal") ? lo : hi) = (lo + hi) / 2;
      same[c] = lo;
    }
    struct Case { const char *name, *process; bool matched; };
    for (const Case& k : {Case{"normal", "normal", false}, Case{"push, same exposure", "push-one", false}, Case{"push, same density", "push-one", true}})
      for (int c = 0; c < 3; ++c) {
        const double level = k.matched ? same[c] : 0;
        std::vector<std::vector<double>> each(kFields);
        parallel(kFields, [&](int i) {
          DyePlane d = plane(kN, 2, 512.0 * (i % 5), 512.0 * (i / 5));
          depositGrains(m, k.process, scaleOf(k.process), c, 500 + i, uniform(level), d);
          each[i] = power(d);
        });
        std::vector<double> all(size_t(kN) * kN);
        for (auto& p : each)
          for (size_t i = 0; i < all.size(); ++i) all[i] += p[i] / kFields;
        auto at = [&](int x, int y) { return all[size_t((y + kN) % kN) * kN + (x + kN) % kN]; };
        auto ring = [&](double from, double to) {
          double sum = 0, n = 0;
          for (int y = -kN / 2; y < kN / 2; ++y)
            for (int x = -kN / 2; x < kN / 2; ++x)
              if (const double f = std::hypot(x, y); f >= from && f < to) sum += at(x, y), ++n;
          return sum / n;
        };
        const double want = m.variance(c, level, k.process), coarse = ring(1, 8);
        const double rings[] = {coarse, ring(8, 16), ring(16, 28), ring(28, 36), ring(36, 64), ring(64, 100), ring(100, 128)};
        const double axes = (at(kLattice, 0) + at(-kLattice, 0) + at(0, kLattice) + at(0, -kLattice) + at(2 * kLattice, 0) * rings[3] / ring(60, 68) + at(0, 2 * kLattice) * rings[3] / ring(60, 68)) / 6;
        if (c == 1) {
          std::printf("%-20s power against the coarsest, at 126/43/23/16/10/6/4.5 um:", k.name);
          for (double v : rings) std::printf(" %.3f", v / coarse);
          std::printf(", variance %.4g\n", want);
        }
        CHECK(std::abs(coarse / want - 1) < 0.1, "%s layer %d: coarse power %g, model %g", k.name, c, coarse, want);
        for (int i = 1; i < 7; ++i) CHECK(rings[i] < 1.05 * rings[i - 1], "%s layer %d: ring %d rises", k.name, c, i);
        CHECK(axes < 1.6 * rings[3], "%s layer %d: the generator cells show, %.2f", k.name, c, axes / rings[3]);
      }
  }
  lap("spectrum");
  // --- pushing or exposing more only adds grains, in the same places
  auto ids = [&](const char* process, double level, uint32_t seed = 7) {
    std::vector<Grain> seen;
    DyePlane d = plane(40, 2);
    depositGrains(m, process, scaleOf(process), 1, seed, uniform(level), d, &seen);
    std::vector<uint64_t> s;
    for (auto& g : seen) s.push_back(g.id);
    std::sort(s.begin(), s.end());
    CHECK(std::adjacent_find(s.begin(), s.end()) == s.end(), "grain ids repeat");
    return s;
  };
  for (double level : levels) {
    auto pull = ids("pull-one", level), normal = ids("normal", level), push = ids("push-one", level), more = ids("normal", level + 0.3);
    CHECK(std::includes(normal.begin(), normal.end(), pull.begin(), pull.end()));
    CHECK(std::includes(push.begin(), push.end(), normal.begin(), normal.end()));
    CHECK(std::includes(more.begin(), more.end(), normal.begin(), normal.end()));
    CHECK(push.size() > normal.size() && normal.size() > pull.size() && more.size() > normal.size());
    std::printf("log exposure %4.1f: %zu grains pulled, %zu normal, %zu pushed; variance x%.2f when pushed\n", level, pull.size(), normal.size(), push.size(),
                m.variance(1, level, "push-one") / m.variance(1, level, "normal"));
  }
  {
    auto a = ids("normal", 0, 1), b = ids("normal", 0, 2);
    std::vector<uint64_t> both;
    std::set_intersection(a.begin(), a.end(), b.begin(), b.end(), std::back_inserter(both));
    CHECK(both.empty());
  }
  // --- the same grains whatever the sampling, and at negative film positions
  {
    DyePlane fine = plane(128, 1, -40, -40), coarse = plane(32, 4, -40, -40);
    depositGrains(m, "normal", 1, 0, 3, uniform(0.3), fine);
    depositGrains(m, "normal", 1, 0, 3, uniform(0.3), coarse);
    double worst = 0;
    for (int y = 0; y < 32; ++y)
      for (int x = 0; x < 32; ++x) {
        double sum = 0;
        for (int j = 0; j < 4; ++j)
          for (int i = 0; i < 4; ++i) sum += fine.dye[size_t(4 * y + j) * 128 + 4 * x + i] / 16;
        worst = std::max(worst, std::abs(sum - coarse.dye[size_t(y) * 32 + x]));
      }
    CHECK(worst < 1e-3, "%g", worst);
  }

  lap("grains");
  // --- rendering: a wall, a hard edge, a bright lamp and black, at about 8 um per pixel
  Scene s;
  s.width = 4000, s.height = 200;  // a thin strip, so the frame stays small at full scale
  s.neutral = {0.6, 1, 0.5};
  const Vec w = e.balanceWhite();
  for (int i = 0; i < 3; ++i) s.toXyz[i][i] = w[i] / s.neutral[i];
  s.rgb.resize(size_t(s.width) * s.height * 3);
  s.clip.assign(size_t(s.width) * s.height, 0);
  for (int y = 0; y < s.height; ++y)
    for (int x = 0; x < s.width; ++x) {
      double v = x < 1500 ? 0.18 : x < 2000 ? 0.02 : x < 2500 ? 0.9 : x < 3000 ? 0 : 0.18 * (1 + 0.5 * std::sin(x * 0.7));
      if (std::hypot(x - 1700, y - 100) < 20) v = 40;
      for (int c = 0; c < 3; ++c) s.rgb[3 * (size_t(y) * s.width + x) + c] = float(v * s.neutral[c]);
    }
  Darkroom d(e);
  d.setScene(s, "strip");
  auto shoot = [&](Json r, Region region, int samples = 16, bool grain = true) {
    d.beginReference(r, 0, region, {samples, grain, true});
    renderAll(d);
    return d.referencePixels();
  };
  // --- the whole and its parts agree exactly, at edges, corners and off the tile grid
  const auto whole = shoot(recipe(), {}, 4);
  const auto wholeDyes = d.referenceDyes();
  for (Region r : {Region{0, 0, 90, 70}, Region{3910, 130, 90, 70}, Region{1461, 37, 101, 77}, Region{1655, 60, 90, 80}}) {
    const auto part = shoot(recipe(), r, 4);
    double worst = 0;
    int pixels = 0;
    for (int y = 0; y < r.height; ++y)
      for (int x = 0; x < r.width; ++x)
        for (int c = 0; c < 3; ++c) {
          const size_t a = size_t(r.y + y) * s.width + r.x + x, b = size_t(y) * r.width + x;
          worst = std::max(worst, double(std::abs(wholeDyes[3 * a + c] - d.referenceDyes()[3 * b + c])));
          pixels = std::max(pixels, std::abs(whole[4 * a + c] - part[4 * b + c]));
        }
    CHECK(worst < 2e-5, "tile differs by %g dye", worst);
    CHECK(pixels <= 1);  // rounding to 8 bits can flip on the last float digit
  }
  lap("tiles");
  // --- rules: seed changes grain; print settings do not; a far corner request is moved inside
  {
    const Region r{600, 40, 96, 96};
    const auto a = shoot(recipe(), r);
    const auto dyes = d.referenceDyes();
    CHECK(shoot(recipe(), r) == a);
    Json j = recipe();
    j["print"]["filterCMY"] = {0, 0.2, 0};
    CHECK(shoot(j, r) != a && d.referenceDyes() == dyes);
    j = recipe();
    j["seed"] = 84217;
    CHECK(shoot(j, r) == a);
    j["seed"] = 5;
    CHECK(shoot(j, r) != a);
    CHECK(d.beginReference(recipe(), 0, {99999, -50, 64, 64})["region"] == Json({3936, 0, 64, 64}));
    bool refused = false;
    try { d.beginReference(recipe(), 0, {0, 0, 512, 512}); } catch (const std::exception&) { refused = true; }
    CHECK(refused);
    // 16 bits hold the same print, finer: the 8-bit one is those values rounded up or down by the dither.
    ReferenceOptions fine;
    fine.samples = 4, fine.sixteen = true;
    d.beginReference(recipe(), 0, {1440, 0, 64, 64}, fine);
    const TileImage deep = d.renderPatch(d.referencePatch(0));
    bool same = !deep.deep.empty() && deep.deep.size() * 4 == deep.pixels.size() * 3, finer = false;
    for (size_t i = 0; same && i < deep.deep.size(); ++i) {
      same = std::abs(deep.deep[i] / 257.0 - deep.pixels[i / 3 * 4 + i % 3]) < 1.003;
      finer |= deep.deep[i] % 257 != 0;
    }
    CHECK(same && finer);
    const Json before = d.render(recipe(), 1024);
    shoot(j, r);
    CHECK(d.render(recipe(), 1024)["printPixels"] == before["printPixels"]);
  }
  // --- a small picture: tiles stay small on film, and enlarging keeps the same film and tone
  {
    Scene t = s;
    t.width = 300, t.height = 200;
    t.rgb.assign(size_t(300) * 200 * 3, 0);
    t.clip.assign(size_t(300) * 200, 0);
    for (size_t i = 0; i < t.rgb.size(); ++i) t.rgb[i] = float((i / 3 % 300 < 150 ? 0.18 : 0.05) * s.neutral[i % 3]);
    Darkroom q(e);
    q.setScene(t, "small");
    CHECK(q.beginReference(recipe(), 0, {})["tiles"].get<int>() > 3000);
    double tone[2]{};
    for (int k = 0; k < 2; ++k) {
      const int big = k ? 1200 : 4200, crop = k ? 32 : 112;  // the same film, sampled at two sizes
      const Json j = q.beginReference(recipe(), big, {big / 8, big / 8, crop, crop}, {16, true, true});
      CHECK(j["width"] == big && j["height"] == big * 2 / 3);
      for (int i = 0; i < q.referenceTiles(); ++i) q.renderReferenceTile(i);
      for (size_t i = 1; i < q.referenceDyes().size(); i += 3) tone[k] += q.referenceDyes()[i] / (crop * crop);
    }
    CHECK(std::abs(tone[0] - tone[1]) < 1e-3, "%g %g", tone[0], tone[1]);
  }
  lap("rules");
  // --- the preview's grain against drawn grains at the same pixel size
  {
    struct Texture { Vec3 mean{}, sd{}, beside{}; };
    auto texture = [](const std::vector<uint8_t>& px, int stride, Region r) {
      Texture t;
      const double n = double(r.width) * r.height, pairs = double(r.width - 1) * r.height;
      for (int c = 0; c < 3; ++c) {
        auto at = [&](int x, int y) { return double(px[4 * (size_t(r.y + y) * stride + r.x + x) + c]); };
        for (int y = 0; y < r.height; ++y) for (int x = 0; x < r.width; ++x) t.mean[c] += at(x, y) / n;
        for (int y = 0; y < r.height; ++y)
          for (int x = 0; x < r.width; ++x) {
            const double v = at(x, y) - t.mean[c];
            t.sd[c] += v * v / n;
            if (x + 1 < r.width) t.beside[c] += v * (at(x + 1, y) - t.mean[c]) / pairs;
          }
        t.beside[c] /= std::max(1e-9, t.sd[c]), t.sd[c] = std::sqrt(t.sd[c]);
      }
      return t;
    };
    for (double level : {0.02, 0.18, 0.7}) {
      Scene t = s;
      t.width = 1024, t.height = 683;
      t.rgb.resize(size_t(1024) * 683 * 3), t.clip.assign(size_t(1024) * 683, 0);
      for (size_t i = 0; i < t.rgb.size(); ++i) t.rgb[i] = float(level * s.neutral[i % 3]);
      Darkroom q(e);
      q.setScene(t, "even" + std::to_string(level));
      for (const char* process : {"normal", "push-one"}) {
        Json j = recipe();
        j["process"] = process;
        const Region r{400, 300, 96, 96};
        q.render(j, 1024);
        const Texture fast = texture(q.pixels(), 1024, {0, 0, 1024, 683});
        q.beginReference(j, 1024, r);
        renderAll(q);
        const Texture drawn = texture(q.referencePixels(), 96, {0, 0, 96, 96});
        std::printf("preview grain, level %.2f %-8s  mean %.1f %.1f %.1f / %.1f %.1f %.1f  sd %.2f %.2f %.2f / %.2f %.2f %.2f  neighbours %.2f %.2f %.2f / %.2f %.2f %.2f (preview / drawn)\n", level, process,
                    fast.mean[0], fast.mean[1], fast.mean[2], drawn.mean[0], drawn.mean[1], drawn.mean[2], fast.sd[0], fast.sd[1], fast.sd[2], drawn.sd[0], drawn.sd[1], drawn.sd[2],
                    fast.beside[0], fast.beside[1], fast.beside[2], drawn.beside[0], drawn.beside[1], drawn.beside[2]);
        for (int c = 0; c < 3; ++c) {
          CHECK(std::abs(fast.mean[c] - drawn.mean[c]) < 1);
          CHECK(std::abs(fast.sd[c] / drawn.sd[c] - 1) < 0.1);
          CHECK(std::abs(fast.beside[c] - drawn.beside[c]) < 0.06);
        }
      }
    }
    // The pattern belongs to the film: it stays while settings change, and a new seed changes it.
    Json j = recipe();
    const std::string first = d.render(j, 1024)["printPixels"];
    j["seed"] = 5;
    CHECK(d.render(j, 1024)["printPixels"] != first);
    CHECK(d.render(recipe(), 1024)["printPixels"] == first);
    d.setPreviewGrain(false);
    const std::string smooth = d.render(recipe(), 1024)["printPixels"];
    CHECK(smooth != first && d.render(j, 1024)["printPixels"] == smooth);
    d.setPreviewGrain(true);
  }
  lap("preview grain");
  // --- sample convergence on identical grains, Experiment 3
  struct Look { double light, sd, amount; };
  auto look = [&](Darkroom& d, Region r, const char* process, int samples, uint32_t seed, bool grain = true) {
    Json j = recipe();
    j["process"] = process, j["seed"] = seed;
    d.beginReference(j, 0, r, {samples, grain, true});
    for (int i = 0; i < d.referenceTiles(); ++i) d.renderReferenceTile(i);
    const auto& px = d.referencePixels();
    double n = double(r.width) * r.height, sum = 0, square = 0, amount = 0;
    for (size_t i = 0; i < size_t(n); ++i) {
      const double v = px[4 * i + 1] / 255.0;
      sum += v / n, square += v * v / n, amount += d.referenceDyes()[3 * i + 1] / n;
    }
    return Look{sum, std::sqrt(std::max(0.0, square - sum * sum)), amount};
  };
  for (const char* process : {"normal", "push-one"})
    for (auto [name, r] : {std::pair{"wall", Region{300, 20, 96, 96}}, std::pair{"edge", Region{1452, 20, 96, 96}}}) {
      Look mean[5]{}, all[40];
      Json warm = recipe();
      warm["process"] = process;
      d.beginReference(warm, 0, r);  // copies below then share the prepared light and print table
      const Region where = r;
      const char* how = process;
      parallel(40, [&](int i) {
        Darkroom own = d;
        all[i] = look(own, where, how, 256 >> (2 * (i / 8)), 1 + i % 8);  // the slow ones start first
      });
      for (int k = 0; k < 5; ++k)
        for (int seed = 0; seed < 8; ++seed) {
          const Look& l = all[8 * (4 - k) + seed];
          mean[k].light += l.light / 8, mean[k].sd += l.sd * l.sd / 8, mean[k].amount += l.amount / 8;
        }
      std::printf("%-8s %s  samples 1/4/16/64/256: print", process, name);
      for (auto& l : mean) std::printf(" %.4f", l.light);
      std::printf(", variance");
      for (auto& l : mean) std::printf(" %.3g", l.sd);
      std::printf("\n");
      // Two refinements in a row stay within the limits, from the 16 samples the program uses.
      for (int k = 3; k < 5; ++k) {
        CHECK(std::abs(mean[k].amount - mean[k - 1].amount) < 0.005 && std::abs(mean[k].light - mean[k - 1].light) < 0.005);
        CHECK(std::abs(mean[k].sd / mean[k - 1].sd - 1) < 0.03, "variance still changes by %.1f%%", 100 * (mean[k].sd / mean[k - 1].sd - 1));
      }
    }
  lap("convergence");
  // --- grain keeps the average tone, and black and white stay clean
  for (Region r : {Region{300, 20, 160, 160}, Region{2150, 20, 160, 160}, Region{2700, 20, 160, 160}}) {
    const Look with = look(d, r, "normal", 16, 1), without = look(d, r, "normal", 16, 1, false);
    std::printf("at x %d: %.4f with grain (sd %.4f), %.4f without\n", r.x, with.light, with.sd, without.light);
    CHECK(std::abs(with.light - without.light) < 0.02);
  }
  lap("tone");
  // --- the fast path: on even greys it has the brightness, strength and softness of drawn grains, at every print size
  {
    // Under tungsten light this grey is strongly coloured, the hardest case: it is up to 1 level off. Neutral greys are within 0.4.
    Darkroom plain = d;
    std::vector<uint8_t> flat(64 * 48 * 4, 118);
    for (size_t i = 3; i < flat.size(); i += 4) flat[i] = 255;
    plain.openPicture(flat.data(), 64, 48);
    struct Stats { double mean[3]{}, sd[3]{}, next[3]{}, second[3]{}; };
    auto stats = [&](Darkroom& own, const Json& j, int longEdge, bool fast) {
      const int kSide = longEdge < 3000 ? 120 : longEdge < 6000 ? 240 : 400;  // enough separate grains at every size
      ReferenceOptions o;
      o.fast = fast;
      own.beginReference(j, longEdge, {longEdge / 2, longEdge / 3, kSide, kSide}, o);
      for (int i = 0; i < own.referenceTiles(); ++i) own.renderReferenceTile(i);
      const auto& px = own.referencePixels();
      Stats s;
      for (int c = 0; c < 3; ++c) {
        auto at = [&](int x, int y) { return double(px[4 * (size_t(y) * kSide + x) + c]) - s.mean[c]; };
        double sum = 0, square = 0, one = 0, two = 0;
        for (int y = 0; y < kSide; ++y)
          for (int x = 0; x < kSide; ++x) sum += at(x, y);
        s.mean[c] = sum / (kSide * kSide);
        for (int y = 0; y < kSide; ++y)
          for (int x = 0; x + 2 < kSide; ++x) square += at(x, y) * at(x, y), one += at(x, y) * at(x + 1, y), two += at(x, y) * at(x + 2, y);
        s.sd[c] = std::sqrt(square / (kSide * (kSide - 2))), s.next[c] = one / square, s.second[c] = two / square;
      }
      return s;
    };
    const int sizes[] = {2000, 4000, 8000, 12000};
    const char* processes[] = {"pull-one", "normal", "push-one"};
    const double stops[] = {-4, -2, 0, 2};
    std::vector<std::array<Stats, 2>> all(48);
    parallel(48, [&](int i) {
      Json j = recipe();
      j["process"] = processes[i / 4 % 3], j["exposureEV"] = stops[i % 4];
      Darkroom own = plain;
      for (int fast = 0; fast < 2; ++fast) all[i][fast] = stats(own, j, sizes[i / 12], fast);
    });
    double mean = 0, sd = 0, next = 0, second = 0;
    for (int i = 0; i < 48; ++i)
      for (int c = 0; c < 3; ++c) {
        const Stats &drawn = all[i][0], &fast = all[i][1];
        mean = std::max(mean, std::abs(fast.mean[c] - drawn.mean[c]));
        if (drawn.sd[c] > 1) sd = std::max(sd, std::abs(fast.sd[c] / drawn.sd[c] - 1));
        if (drawn.sd[c] > 1) next = std::max(next, std::abs(fast.next[c] - drawn.next[c])), second = std::max(second, std::abs(fast.second[c] - drawn.second[c]));
      }
    std::printf("fast against drawn, worst of 48 greys: mean %.2f levels, strength %.1f%%, likeness of neighbours %.3f and %.3f\n", mean, 100 * sd, next, second);
    CHECK(mean < 1.2 && sd < 0.09 && next < 0.05 && second < 0.05);
    // The same pixels whatever the tiles, and from a helper without the photograph.
    ReferenceOptions o;
    o.fast = true;
    d.beginReference(recipe(), 0, {1000, 0, 600, 190}, o);
    for (int i = 0; i < d.referenceTiles(); ++i) d.renderReferenceTile(i);
    const std::vector<uint8_t> whole = d.referencePixels();
    const Json job = d.beginReference(recipe(), 0, {1230, 60, 90, 90}, o);
    d.renderReferenceTile(0);
    bool same = true;
    for (int y = 0; y < 90; ++y) same &= std::equal(&d.referencePixels()[size_t(y) * 90 * 4], &d.referencePixels()[size_t(y) * 90 * 4] + 360, &whole[(size_t(y + 60) * 600 + 230) * 4]);
    Darkroom helper(readProfileDir(argv[1]));
    helper.beginPatches(recipe(), job["width"], job["height"], job["light"][0], job["light"][1], o);
    CHECK(same && helper.renderPatch(d.referencePatch(0)).pixels == d.referencePixels());
    o.negative = true;
    bool refused = false;
    try { d.beginReference(recipe(), 0, {0, 0, 64, 64}, o); } catch (const std::exception&) { refused = true; }
    CHECK(refused);
  }
  lap("fast path");
  return report();
}
