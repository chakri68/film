// Usage: test_darkroom PROFILE_DIR FIXTURE_DIR [OUTPUT_DIR]
#include <algorithm>
#include <cmath>
#include <random>
#include <cstring>

#include "check.hpp"
#include "darkroom.hpp"
#include "files.hpp"
using namespace darkroom;

static Json recipe() {
  return Json::parse(R"({"schemaVersion":1,"source":{"balance":"tungsten"},"reconstruction":{"highlights":"estimated","maxExtensionEV":3},
    "fit":"contain","stock":"night-500t@1","exposureEV":0,"process":"normal",
    "print":{"paper":"colour-paper@1","enlarger":"enlarger@1","calibration":"print-calibration@1","exposureEV":0,"filterCMY":[0,0,0],"view":"D50"},
    "render":{"display":"display-optimised"}})");
}
static bool has(const Json& list, const char* what) { return std::find(list.begin(), list.end(), what) != list.end(); }
template <class F>
static std::string failure(F f) {
  try { f(); } catch (const std::exception& e) { return e.what(); }
  return "";
}

int main(int argc, char** argv) {
  const std::string profiles = argc > 1 ? argv[1] : "profiles", raws = argc > 2 ? argv[2] : "fixtures/raw";
  const Files files = readProfileDir(profiles);
  auto engine = [&](const Files& f) { return Engine(loadProfiles(f, true), calibrationFromJson(f.at("print-calibration.json"))); };
  const Engine e = engine(files);

  // --- demosaicing: a plane per channel is recovered exactly, and nearly so at the borders
  {
    const int W = 24, H = 18;
    auto plane = [](int c, int x, int y) { return 0.2f + 0.1f * c + 0.004f * x + 0.002f * y; };
    for (auto cfa : {std::array{Site::R, Site::G, Site::G, Site::B}, std::array{Site::B, Site::G, Site::G, Site::R}, std::array{Site::G, Site::R, Site::B, Site::G}}) {
      std::vector<float> m(W * H), rgb;
      std::vector<uint8_t> hot(W * H), clip;
      for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) m[y * W + x] = plane(int(cfa[(y & 1) * 2 + (x & 1)]), x, y);
      demosaic(m, hot, cfa, {1, 1, 1}, W, H, rgb, clip);
      double inside = 0, border = 0;  // the outer pixels see mirrored neighbours
      for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x)
          for (int c = 0; c < 3; ++c) {
            double& worst = x >= 4 && y >= 4 && x < W - 4 && y < H - 4 ? inside : border;
            worst = std::max(worst, double(std::abs(rgb[(y * W + x) * 3 + c] - plane(c, x, y))));
          }
      CHECK(inside < 1e-6 && border < 0.01, "%g %g", inside, border);
    }
  }
  // --- a grey edge stays grey, on a camera whose blue is much weaker than its green
  {
    const int W = 96, H = 96;
    const Vec neutral{0.79, 1, 0.35};
    for (double angle : {0.0, 0.2, 0.7854, 1.2, 1.5708}) {
      std::vector<float> m(W * H), rgb;
      std::vector<uint8_t> hot(W * H), clip;
      const std::array cfa{Site::R, Site::G, Site::G, Site::B};
      auto light = [&](int x, int y) { return 0.05 + 0.75 / (1 + std::exp(-2 * ((x - 48) * std::cos(angle) + (y - 48) * std::sin(angle)))); };
      for (int y = 0; y < H; ++y)
        for (int x = 0; x < W; ++x) m[y * W + x] = float(light(x, y) * neutral[int(cfa[(y & 1) * 2 + (x & 1)])]);
      demosaic(m, hot, cfa, neutral, W, H, rgb, clip);
      double colour = 0;
      for (int y = 4; y < H - 4; ++y)
        for (int x = 4; x < W - 4; ++x)
          for (int c = 0; c < 3; c += 2) colour = std::max(colour, std::abs(rgb[3 * (y * W + x) + c] / neutral[c] - rgb[3 * (y * W + x) + 1]));
      std::printf("grey edge at %2.0f degrees: false colour at most %.3f of a 0.75 step\n", angle * 57.3, colour);
      CHECK(colour < 0.1, "%g", colour);
    }
  }
  // --- a synthetic lamp: known light, then clipped like a sensor
  auto lamp = [&](double peak, bool clipIt, double radius = 10) {
    Scene s;
    s.width = 360, s.height = 240;
    s.neutral = {0.6, 1, 0.5};
    Mat toCam = {{{0.6, 0, 0}, {0, 1, 0}, {0, 0, 0.5}}};
    Vec white = e.balanceWhite();
    Mat xyz{};
    for (int i = 0; i < 3; ++i) xyz[i][i] = white[i];
    s.toXyz = multiply(xyz, inverse(toCam));  // neutral maps to the stock's balance white
    s.rgb.resize(360 * 240 * 3), s.clip.resize(360 * 240);
    for (int y = 0; y < 240; ++y)
      for (int x = 0; x < 360; ++x) {
        double d = std::hypot(x - 180, y - 120), v = 0.02 + peak * std::exp(-0.5 * d * d / (radius * radius));
        double cam[3] = {v * 0.6 * 1.2, v, v * 0.5 * 0.7};  // warm light
        for (int c = 0; c < 3; ++c) {
          size_t i = size_t(y) * 360 + x;
          if (clipIt && cam[c] >= 1) cam[c] = 1, s.clip[i] |= 1 << c;
          s.rgb[3 * i + c] = float(cam[c]);
        }
      }
    return s;
  };
  {
    const Scene truth = lamp(8, false), seen = lamp(8, true);
    auto ext = extendHighlights(seen, 3);
    size_t clipped = std::count_if(seen.clip.begin(), seen.clip.end(), [](uint8_t c) { return c != 0; });
    CHECK(ext.size() == clipped && clipped > 0);
    CHECK(extendHighlights(truth, 3).empty() && extendHighlights(seen, 0).empty());
    for (auto& x : ext) {
      CHECK(seen.clip[x.pixel] != 0);
      for (int c = 0; c < 3; ++c) {
        float was = seen.rgb[3 * x.pixel + c];
        if (!(seen.clip[x.pixel] >> c & 1)) CHECK(x.rgb[c] == was);
        CHECK(x.rgb[c] >= was && x.rgb[c] <= was * 8.001f, "%g from %g", x.rgb[c], was);
      }
    }
    for (double radius : {3.0, 10.0, 30.0})
      for (double peak : {2.0, 8.0, 32.0, 128.0}) {
        const Scene t = lamp(peak, false, radius), k = lamp(peak, true, radius);
        double recorded = 0, estimated = 0, real = 0;
        for (auto& x : extendHighlights(k, 3))
          for (int c = 0; c < 3; ++c) recorded += k.rgb[3 * x.pixel + c], estimated += x.rgb[c], real += t.rgb[3 * x.pixel + c];
        std::printf("lamp radius %4.1f mm peak %3.0fx: recorded %3.0f%%, estimated %3.0f%% of true light\n", radius / 10, peak, 100 * recorded / real, 100 * estimated / real);
        CHECK(estimated >= recorded && estimated < 1.6 * real);
        if (peak >= 8) CHECK(std::abs(estimated / real - 1) < std::abs(recorded / real - 1));
      }
  }
  // --- a warm lamp in a finished picture, whose highlights flatten before they clip
  {
    auto flatten = [](double v) { return v < 0.7 ? v : 0.7 + 0.3 * (1 - std::exp(-(v - 0.7) / 0.3)); };
    auto picture = [&](auto colour) {
      Scene s;
      s.width = 360, s.height = 240, s.finished = true;
      s.rgb.resize(3 * 360 * 240), s.clip.resize(360 * 240);
      for (int i = 0; i < 360 * 240; ++i) {
        const Vec light = colour(i % 360, i / 360);
        for (int c = 0; c < 3; ++c) {
          double v = flatten(light[c]);
          v += 0.012 * ((i * 7919 + c * 31) % 13 / 6.0 - 1);  // compression noise
          if (v >= 0.99) s.clip[i] |= uint8_t(1 << c), v = 1;
          s.rgb[3 * i + c] = float(v);
        }
      }
      return s;
    };
    const Scene wall = picture([](int x, int y) {
      const double d = std::hypot(x - 180, y - 120), v = 0.2 + 5 * std::exp(-d / 45);
      return Vec{v, 0.33 * v, 0.05 * v};
    });
    double recorded = 0, estimated = 0, brightest = 0;
    int n = 0;
    std::vector<float> red(360 * 240);
    for (int i = 0; i < 360 * 240; ++i) red[i] = wall.rgb[3 * i];
    for (auto& x : extendHighlights(wall, 3)) {
      red[x.pixel] = x.rgb[0];
      if (!wall.clip[x.pixel]) continue;
      const float* was = &wall.rgb[3 * x.pixel];
      recorded += std::abs(std::log2(was[1] / was[0] / 0.33)), estimated += std::abs(std::log2(x.rgb[1] / x.rgb[0] / 0.33)), ++n;
      brightest = std::max(brightest, double(x.rgb[1] / x.rgb[0]));
    }
    std::printf("warm glow: green against red is off by %.2f stops as recorded, %.2f estimated, highest ratio %.2f\n", recorded / n, estimated / n, brightest);
    CHECK(n > 1000 && estimated < 0.35 * recorded && brightest < 0.7);
    double speckle = 0;  // the largest step between neighbours, in stops
    for (int y = 0; y < 240; ++y)
      for (int x = 1; x < 360; ++x) speckle = std::max(speckle, double(std::abs(std::log2(red[y * 360 + x] / red[y * 360 + x - 1]))));
    std::printf("warm glow: largest step between neighbours %.2f stops\n", speckle);
    CHECK(speckle < 0.5);
    // Lost in every channel, a strong warm light still goes from red through green to blue, not to pink.
    const Scene flame = picture([](int x, int y) {
      const double v = std::hypot(x - 180, y - 120) < 30 ? 60 : 0.5;
      return Vec{v, 0.3 * v, 0.06 * v};
    });
    int core = 0;
    for (auto& x : extendHighlights(flame, 2)) {
      if (flame.clip[x.pixel] != 7) continue;
      CHECK(x.rgb[0] > 1.5 * x.rgb[1] && x.rgb[1] > 1.2 * x.rgb[2], "%g %g %g", x.rgb[0], x.rgb[1], x.rgb[2]);
      ++core;
    }
    CHECK(core > 1000, "%d", core);
    // A shaded yellow ball in front of a red wall takes its colour from itself, not from the wall.
    const Scene ball = picture([](int x, int y) {
      const double d = std::hypot(x - 180, y - 120) / 70;
      if (d >= 1) return Vec{0.5, 0.08, 0.05};
      const double v = 1.6 * std::sqrt(1 - d * d);
      return Vec{v, 0.75 * v, 0.1 * v};
    });
    double worst = 1;
    for (auto& x : extendHighlights(ball, 3)) worst = std::min(worst, double(x.rgb[1] / x.rgb[0]));
    std::printf("yellow ball on a red wall: lowest green against red %.2f of a true 0.75\n", worst);
    CHECK(worst > 0.5);
  }
  // --- layer matrix and sampled print against the spectral model
  std::printf("layer matrix: rms %.2f stops, worst %.2f stops\n", e.layerFit().rmsStops, e.layerFit().worstStops);
  CHECK(e.layerFit().rmsStops < 0.35);
  Vec white = multiply(e.layerFit().matrix, e.balanceWhite());
  for (double v : white) CHECK(std::abs(v * 0.18 - 1) < 1e-9);
  for (Display mode : {Display::Optimised, Display::Proof})
    for (Vec3 cmy : {Vec3{0, 0, 0}, Vec3{0.1, -0.2, 0.3}}) {
      PrintTransform t = e.printTransform(0.5, cmy, mode, "normal");
      // Worst case is judged in light: one near-black channel of a bright colour can be many
      // encoded levels off without any visible change.
      double worst = 0;
      std::vector<double> errors;
      auto light = [](double v) { return v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4); };
      for (double r = -2.2; r <= 2.6; r += 0.23)
        for (double g = -2.2; g <= 2.6; g += 0.23)
          for (double b = -2.2; b <= 2.6; b += 0.23) {
            Vec3 a = e.develop({std::pow(10, r), std::pow(10, g), std::pow(10, b)}, 0, "normal");
            Vec3 want = e.display(e.printXYZ(a, 0.5, cmy), mode);
            float in[3] = {float(a[0]), float(a[1]), float(a[2])}, got[3];
            t.apply(in, got);
            for (int c = 0; c < 3; ++c) {
              worst = std::max(worst, std::abs(light(got[c]) - light(want[c])));
              errors.push_back(std::abs(got[c] - want[c]) * 255);
            }
          }
      std::nth_element(errors.begin(), errors.begin() + errors.size() * 99 / 100, errors.end());
      const double p99 = errors[errors.size() * 99 / 100];
      std::printf("sampled print: 99%% within %.2f of 255, worst %.4f of white in light\n", p99, worst);
      CHECK(p99 < 2.5);
      CHECK(worst < 0.025);
    }
  // --- scatter
  {
    Darkroom d(e);
    Scene s = lamp(0, false);
    d.setScene(s, "flat");
    d.render(recipe(), 360);
    for (size_t i = 3; i < d.layers().size(); ++i)
      if (std::abs(d.layers()[i] / d.layers()[i % 3] - 1) > 1e-4) { CHECK(false, "uniform field changed"); break; }

    auto spread = [&](const Engine& with) {  // share of a point's light found away from it
      Darkroom q(with);
      Scene p = lamp(0, false);
      for (float& v : p.rgb) v = 0;
      size_t i = (size_t(120) * 360 + 180) * 3;
      p.rgb[i] = 0.6f, p.rgb[i + 1] = 1, p.rgb[i + 2] = 0.5f;
      q.setScene(p, "point");
      q.render(recipe(), 360);
      Vec3 out{}, all{};
      for (size_t k = 0; k < q.layers().size(); ++k) all[k % 3] += q.layers()[k], out[k % 3] += k / 3 == i / 3 ? 0 : q.layers()[k];
      for (int c = 0; c < 3; ++c) {
        CHECK(std::abs(all[c] * 0.18 - 1) < 1e-3, "light lost: %g", all[c] * 0.18);
        out[c] /= all[c];
      }
      return out;
    };
    Vec3 halo = spread(e);
    CHECK(halo[0] > halo[1] && halo[1] > halo[2] && halo[0] > 0.01, "%g %g %g", halo[0], halo[1], halo[2]);
    Files off = files;
    off["night-500t.json"]["scatter"]["haloShare"] = {0, 0, 0};
    for (double v : spread(engine(off))) CHECK(v < 1e-6);
  }
  // --- stages
  {
    // --- a phone picture with a gain map and wide colours
    {
      const int W = 320, H = 240;
      std::vector<uint8_t> flat(W * H * 4, 255);
      for (int i = 0; i < W * H; ++i) {
        const bool lamp = std::hypot(i % W - 160, i / W - 120) < 40;
        for (int c = 0; c < 3; ++c) flat[4 * i + c] = lamp ? (c == 2 ? 180 : 255) : uint8_t(120 - 30 * c);
      }
      GainMap map{80, 60, std::vector<float>(80 * 60, 0.9f), 0.015f, 0.015f};
      for (int i = 0; i < 80 * 60; ++i)
        if (std::hypot(i % 80 - 39.5, i / 80 - 29.5) < 14) map.stops[i] = 2.0f;
      const Scene plain = sceneFromPicture(flat.data(), W, H), lit = sceneFromPicture(flat.data(), W, H, Primaries::Srgb, map);
      const size_t wall = 3 * (20 * W + 20), lamp = 3 * (120 * W + 160);
      for (int c = 0; c < 3; ++c) {
        CHECK(std::abs(lit.rgb[wall + c] - plain.rgb[wall + c]) < 1e-6, "the exposure of the rest stays");
        CHECK(std::abs(lit.rgb[lamp + c] - ((plain.rgb[lamp + c] + 0.015f) * std::exp2(1.1f) - 0.015f)) < 1e-4);
      }
      CHECK(lit.clip == plain.clip);
      // A bright sky over most of the frame must not darken the ground.
      GainMap sky{80, 60, std::vector<float>(80 * 60, 2.0f), 0, 0};
      for (int i = 80 * 45; i < 80 * 60; ++i) sky.stops[i] = 0.9f;
      const Scene under = sceneFromPicture(flat.data(), W, H, Primaries::Srgb, sky);
      const size_t ground = 3 * (220 * W + 20);
      CHECK(std::abs(under.rgb[ground] - plain.rgb[ground]) < 1e-6 && std::abs(under.rgb[wall] - plain.rgb[wall] * std::exp2(1.1f)) < 1e-4);
      // What was recorded is never lowered, and the cap holds for recorded and estimated light together.
      for (double cap : {1.0, 3.0})
        for (auto& x : extendHighlights(lit, cap))
          for (int c = 0; c < 3; ++c) {
            const float was = lit.rgb[3 * x.pixel + c];
            CHECK(x.rgb[c] >= was && x.rgb[c] <= std::max(was * 1.0001f, float(std::exp2(cap)) * 1.02f * plain.rgb[3 * x.pixel + c]), "%g from %g", x.rgb[c], was);
          }
      // The same numbers mean a stronger red in Display P3, and white stays white.
      const Scene wide = sceneFromPicture(flat.data(), W, H, Primaries::DisplayP3);
      const Vec red{1, 0, 0}, one{1, 1, 1}, a = multiply(plain.toXyz, red), b = multiply(wide.toXyz, red), wa = multiply(plain.toXyz, one), wb = multiply(wide.toXyz, one);
      CHECK(b[0] / (b[0] + b[1] + b[2]) > a[0] / (a[0] + a[1] + a[2]) + 0.03);
      for (int c = 0; c < 3; ++c) CHECK(std::abs(wa[c] - wb[c]) < 1e-3);
      Darkroom p(e);
      const Json m = p.openPicture(flat.data(), W, H, Primaries::DisplayP3, map);
      CHECK(m["wideColour"] == true && std::abs(m["extraHighlightStops"].get<double>() - 1.1) < 1e-4);
      const Json first = p.render(recipe(), 320);
      p.openPicture(flat.data(), W, H);
      CHECK(p.render(recipe(), 320)["printPixels"] != first["printPixels"]);
    }
    // --- a sharp print beside the small one: each keeps its own stages
    {
      Darkroom s(e);
      std::vector<uint8_t> ramp(size_t(1500) * 1000 * 4, 255);
      for (size_t i = 0; i < ramp.size(); i += 4) ramp[i] = uint8_t(i / 4 % 1500 / 8), ramp[i + 1] = 90, ramp[i + 2] = uint8_t(i / 4 / 1500 / 8);
      s.openPicture(ramp.data(), 1500, 1000);
      const Json small = s.render(recipe(), 1024), sharp = s.render(recipe(), 1400);
      CHECK(small["width"] == 1024 && sharp["width"] == 1400 && s.pixels().size() == size_t(1400) * 933 * 4);
      CHECK(small["negative"] == sharp["negative"] && small["print"] == sharp["print"], "the size is not part of a print's identity");
      const Json again = s.render(recipe(), 1024);
      CHECK(again["computed"].empty() && again["printPixels"] == small["printPixels"] && s.pixels().size() == size_t(1024) * 683 * 4);
      CHECK(s.render(recipe(), 1400)["computed"].empty());
    }
    // --- the inspector agrees with the print it describes
    {
      std::vector<uint8_t> patches(360 * 240 * 4, 255);
      for (int i = 0; i < 360 * 240; ++i) {
        const int k = (i % 360) / 60 + 6 * (i / 360 / 60);  // 24 flat patches
        for (int c = 0; c < 3; ++c) patches[4 * i + c] = uint8_t((40 + 83 * k * (c + 1) + 31 * c) % 256);
      }
      Darkroom i(e);
      CHECK(failure([&] { i.inspect(recipe(), 360, 0.5, 0.5); }) == "Open a photograph first.");
      i.openPicture(patches.data(), 360, 240);
      i.setPreviewGrain(false);
      Json r = recipe();
      r["source"]["balance"] = "as-shot";
      for (const char* process : {"normal", "push-one"})
        for (const char* display : {"display-optimised", "print-proof"}) {
          r["process"] = process, r["render"]["display"] = display, r["exposureEV"] = 0.5, r["print"]["exposureEV"] = -0.25, r["print"]["filterCMY"] = {0.05, -0.1, 0.1};
          const Json shown = i.render(r, 360);
          double worst = 0;
          for (int k = 0; k < 24; ++k) {
            const int x = k % 6 * 60 + 30, y = k / 6 * 60 + 30;
            const Json spot = i.inspect(r, 360, (x + 0.5) / 360, (y + 0.5) / 240);
            for (int c = 0; c < 3; ++c) {
              worst = std::max(worst, std::abs(spot["print"]["rgb"][c].get<double>() * 255 - i.pixels()[4 * (y * 360 + x) + c]));
              CHECK(spot["film"]["dye"][c].get<double>() >= 0 && spot["paper"]["dye"][c].get<double>() >= 0);
            }
          }
          std::printf("inspector against the print, %s, %s: within %.1f of 255\n", process, display, worst);
          CHECK(worst < 3);
          CHECK(i.render(r, 360)["printPixels"] == shown["printPixels"] && i.render(r, 360)["computed"].empty(), "inspecting must not disturb the print");
        }
      // Mid grey under the camera's own light: no stops from grey anywhere, and the aim brightness.
      std::vector<uint8_t> grey(64 * 64 * 4, 118);
      i.openPicture(grey.data(), 64, 64);
      Json plain = recipe();
      plain["source"]["balance"] = "as-shot";
      const Json g = i.inspect(plain, 64, 0.5, 0.5);
      for (int c = 0; c < 3; ++c) {
        CHECK(std::abs(g["light"][c].get<double>()) < 0.05, "%g", g["light"][c].get<double>());
        CHECK(std::abs(g["paper"]["light"][c].get<double>()) < 0.05);
        CHECK(g["film"]["place"][c] == "straight" && g["paper"]["place"][c] == "straight");
      }
      CHECK(std::abs(g["print"]["brightness"].get<double>() - 0.18) < 0.01 && g["clipped"] == 0);
      plain["exposureEV"] = 5;
      CHECK(i.inspect(plain, 64, 0, 0)["paper"]["place"][1] == "start");  // dense negative, bare paper
      plain["print"]["exposureEV"] = 3, plain["exposureEV"] = -5;
      const Json dark = i.inspect(plain, 64, 1, 1);
      CHECK(dark["film"]["place"][1] == "start" && dark["paper"]["place"][1] == "end");
      CHECK(failure([&] { i.inspect(plain, 64, 1.1, 0); }) == "The spot is outside the print.");
    }
    Darkroom d(e);
    CHECK(failure([&] { d.render(recipe(), 360); }) == "Open a photograph first.");
    d.setScene(lamp(8, true), "lamp");
    Json r = recipe(), a = d.render(r, 360);
    const auto first = d.pixels();
    CHECK(a["computed"] == Json({"highlights", "light", "negative", "print"}));
    r["print"]["filterCMY"] = {0, 0.2, 0};
    r["print"]["exposureEV"] = 0.5;
    Json b = d.render(r, 360);
    CHECK(b["computed"] == Json({"print"}) && b["negative"] == a["negative"] && b["negativePixels"] == a["negativePixels"]);
    CHECK(b["print"] != a["print"] && d.pixels() != first);
    r["render"]["display"] = "print-proof";
    Json p = d.render(r, 360);
    CHECK(p["print"] == b["print"] && p["computed"] == Json({"print"}) && p["printPixels"] != b["printPixels"]);
    r = recipe();
    r["exposureEV"] = -1;
    Json c = d.render(r, 360);
    CHECK(c["computed"] == Json({"negative", "print"}) && c["negative"] != a["negative"]);
    r["reconstruction"]["highlights"] = "measured";
    CHECK(has(d.render(r, 360)["computed"], "highlights"));
    CHECK(d.render(r, 180)["negative"] == d.render(r, 360)["negative"], "identity must not depend on size");
    Json back = d.render(recipe(), 360);
    CHECK(back["printPixels"] == a["printPixels"] && d.pixels() == first);
    CHECK(a["addedLight"].get<double>() > 0 && d.render(r, 360)["addedLight"].get<double>() == 0);

    // 18% grey in balance light prints neutral
    Scene grey = lamp(0, false);
    for (size_t i = 0; i < grey.rgb.size(); ++i) grey.rgb[i] = float(0.18 * grey.neutral[i % 3]);
    d.setScene(grey, "grey");
    d.setPreviewGrain(false);
    d.render(recipe(), 360);
    auto px = d.pixels();
    CHECK(std::abs(px[0] - px[1]) <= 2 && std::abs(px[1] - px[2]) <= 2 && px[1] > 110 && px[1] < 122, "%d %d %d", px[0], px[1], px[2]);
  }
  // --- finished pictures are accepted, marked approximate, and mid grey stays neutral as shot
  {
    std::vector<uint8_t> grey(64 * 32 * 4, 118);
    grey[0] = 255;
    Darkroom d(e);
    d.setPreviewGrain(false);
    Json m = d.openPicture(grey.data(), 64, 32), r = recipe();
    CHECK(m["approximate"] == true && !m["warnings"].empty() && m["clipping"]["count"][0] == 1);
    r["source"]["balance"] = "as-shot";
    d.render(r, 64);
    const uint8_t* p = &d.pixels()[(16 * 64 + 32) * 4];
    CHECK(std::abs(p[0] - p[1]) <= 2 && std::abs(p[1] - p[2]) <= 2 && std::abs(p[1] - 116) <= 3, "%d %d %d", p[0], p[1], p[2]);
  }
  // --- sensor noise: flat areas calm down, averages and edges stay
  {
    const int W = 240, H = 160;
    Scene s;
    s.width = W, s.height = H, s.noise.known = true;
    s.noise.perLight = {3e-4, 3e-4, 3e-4}, s.noise.floor = {4e-6, 4e-6, 4e-6};
    s.toXyz = {{{0.41, 0.36, 0.18}, {0.21, 0.72, 0.07}, {0.02, 0.12, 0.95}}};
    std::vector<float> truth;
    std::mt19937 gen(5);
    std::normal_distribution<double> chance;
    for (int y = 0; y < H; ++y)
      for (int x = 0; x < W; ++x) {
        // Dim on the left, then a bright half, and fine stripes below.
        const double v = y >= 100 ? (x / 2 % 2 ? 0.12 : 0.04) : x < 120 ? 0.01 : 0.2;
        for (double share : {1.0, 0.6, 0.15}) {
          truth.push_back(float(v * share));
          s.rgb.push_back(float(v * share + chance(gen) * std::sqrt(3e-4 * v * share + 4e-6)));
        }
      }
    s.clip.assign(size_t(W) * H, 0);
    const size_t clipped = size_t(40) * W + 40;
    s.clip[clipped] = 1;
    const auto quiet = reduceNoise(s);
    auto error = [&](const std::vector<float>& v, int x0, int x1, int y0, int y1, int c, double& mean) {
      double square = 0, n = double(x1 - x0) * (y1 - y0);
      mean = 0;
      for (int y = y0; y < y1; ++y)
        for (int x = x0; x < x1; ++x) {
          const size_t i = 3 * (size_t(y) * W + x) + c;
          const double d = v[i] - truth[i];
          mean += d / n, square += d * d / n;
        }
      return std::sqrt(square);
    };
    double was, now;
    for (int c = 0; c < 3; ++c) {
      for (int x0 : {10, 130}) {
        const double before = error(s.rgb, x0, x0 + 100, 10, 90, c, was), after = error(quiet, x0, x0 + 100, 10, 90, c, now);
        CHECK(after < 0.35 * before, "flat channel %d: %g from %g", c, after, before);
        CHECK(std::abs(now - was) < 0.02 * before, "the average moved by %g", now - was);
      }
      const double stripes = error(quiet, 10, 230, 106, 154, c, now), edge = error(quiet, 117, 123, 10, 90, c, now);
      CHECK(stripes < 1.05 * error(s.rgb, 10, 230, 106, 154, c, was) && edge < 1.05 * error(s.rgb, 117, 123, 10, 90, c, was), "detail lost in channel %d", c);
    }
    for (int c = 0; c < 3; ++c) CHECK(quiet[3 * clipped + c] == s.rgb[3 * clipped + c]);
    // Only when the recipe asks, only when the strength is known, and back again without a trace.
    Darkroom n(e);
    n.setScene(s, "noisy");
    Json r = recipe(), q = recipe();
    q["reconstruction"]["noise"] = "estimated";
    const Json plain = n.render(r, 240), calm = n.render(q, 240), back = n.render(r, 240);
    CHECK(calm["computed"][0] == "noise" && calm["printPixels"] != plain["printPixels"] && calm["negative"] != plain["negative"]);
    CHECK(back["printPixels"] == plain["printPixels"]);
    s.noise.known = false;
    n.setScene(s, "unknown");
    CHECK(n.render(q, 240)["printPixels"] == plain["printPixels"]);
  }
  // --- dithering: smooth shadows keep their average in 8 bits, whole values stay, and tiles agree with the whole frame
  {
    PrintTransform flat;  // gives back its input
    flat.n = 2, flat.low = {0, 0, 0}, flat.scale = {1, 1, 1};
    for (int i = 0; i < 8; ++i)
      for (int bit : {4, 2, 1}) flat.grid.push_back(i & bit ? 1.f : 0.f);
    flat.grid.push_back(0);
    const int W = 64, H = 64;
    std::vector<float> in(W * H * 3);
    std::vector<uint8_t> out(W * H * 4);
    for (double level : {0.0, 0.1, 7.0, 9.25, 9.5, 14.9, 200.3, 254.6, 255.0}) {
      std::fill(in.begin(), in.end(), float(level / 255));
      flat.apply(in.data(), out.data(), W, H);
      for (int c = 0; c < 3; ++c) {
        double mean = 0;
        int low = 255, high = 0;
        for (int i = 0; i < W * H; ++i) mean += out[4 * i + c] / double(W * H), low = std::min<int>(low, out[4 * i + c]), high = std::max<int>(high, out[4 * i + c]);
        CHECK(std::abs(mean - level) < 0.01, "%g became %g", level, mean);
        CHECK(high - low <= 1 && out[3] == 255, "%g spread from %d to %d", level, low, high);
      }
    }
    std::vector<uint8_t> dim(128 * 96 * 4, 255);
    for (int i = 0; i < 128 * 96; ++i)
      for (int c = 0; c < 3; ++c) dim[4 * i + c] = uint8_t(i % 128 / 4);
    Darkroom d(e);
    d.openPicture(dim.data(), 128, 96);
    auto part = [&](Region region) {
      const Json j = d.beginReference(recipe(), 0, region, {});
      for (int i = 0; i < j["tiles"]; ++i) d.renderReferenceTile(i);
      return d.referencePixels();
    };
    const auto whole = part({}), crop = part({37, 21, 50, 40});
    int wrong = 0;
    for (int y = 0; y < 40; ++y)
      for (int x = 0; x < 200; ++x) wrong += crop[200 * y + x] != whole[4 * (128 * (21 + y) + 37) + x];
    CHECK(wrong == 0, "%d values of a close-up differ from the whole print", wrong);
  }
  // --- the light table: the negative alone, and the print as if nobody had looked
  {
    for (const char* process : {"normal", "push-one", "pull-one"}) {
      const Preset& preset = e.profiles().presets.at(process);
      const PrintTransform table = e.lightTableTransform(process);
      const Vec3 bare = e.lightTable(preset.fogDye);
      CHECK(bare[1] > 0.2 && bare[1] < 0.8 && bare[0] > bare[2], "film without a picture is orange and lets %g through", bare[1]);
      double worst = 0, before = 1;
      for (double ev = -6; ev <= 8; ev += 0.25) {
        const Vec3 dyes = e.develop({1.3, 1, 0.6}, ev, process), xyz = e.lightTable(dyes), want = e.display(xyz, Display::Proof);
        CHECK(xyz[1] <= before + 1e-12, "more exposure at %g let more light through", ev);
        before = xyz[1];
        const float in[3] = {float(dyes[0]), float(dyes[1]), float(dyes[2])};
        float got[3];
        table.apply(in, got);
        for (int c = 0; c < 3; ++c) worst = std::max(worst, std::abs(got[c] - want[c]));
      }
      CHECK(worst < 1.5 / 255, "%s is off by %g", process, worst);
    }
    std::vector<uint8_t> ramp(96 * 64 * 4, 255);
    for (int i = 0; i < 96 * 64; ++i)
      for (int c = 0; c < 3; ++c) ramp[4 * i + c] = uint8_t((i % 96) * (c == 1 ? 2.6 : 2));
    Darkroom t(e), untouched(e);
    t.openPicture(ramp.data(), 96, 64), untouched.openPicture(ramp.data(), 96, 64);
    Json r = recipe(), other = recipe();
    other["print"]["exposureEV"] = 1, other["print"]["filterCMY"] = {0.1, 0.2, 0};
    const Json print = t.render(r, 96);
    const std::vector<uint8_t> printed = t.pixels();
    const Json shown = t.lightTable(r, 96);
    const std::vector<uint8_t> negative = t.tablePixels();
    CHECK(shown["computed"].empty() && shown["negativePixels"] == print["negativePixels"] && t.pixels() == printed);
    t.lightTable(other, 96);
    CHECK(t.tablePixels() == negative, "print settings changed the negative");
    Json brighter = r;
    brighter["exposureEV"] = 2;
    t.lightTable(brighter, 96);
    CHECK(t.tablePixels() != negative);
    CHECK(t.render(r, 96)["printPixels"] == print["printPixels"] && untouched.render(r, 96)["printPixels"] == print["printPixels"]);
    // A close-up of the negative: the same film as in the print, in the colours of the table, whatever the print settings.
    {
      std::vector<uint8_t> flat(64 * 48 * 4, 255);
      for (size_t i = 0; i < flat.size(); ++i) flat[i] = i % 4 < 3 ? 118 : 255;
      Darkroom f(e);
      f.openPicture(flat.data(), 64, 48);
      auto close = [&](const Json& settings, bool table) {
        ReferenceOptions options;
        options.samples = 16, options.negative = table, options.keepDyes = true;
        const Json job = f.beginReference(settings, 4000, {1900, 1400, 96, 96}, options);
        for (int i = 0; i < job["tiles"]; ++i) f.renderReferenceTile(i);
        return std::pair{f.referencePixels(), f.referenceDyes()};
      };
      const auto before = close(r, false), film = close(r, true), again = close(other, true), after = close(r, false);
      CHECK(before.first == after.first && film.first == again.first && film.first != before.first);
      CHECK(film.second == before.second, "the print and the negative came from different film");
      f.setPreviewGrain(false);
      f.lightTable(r, 64);
      for (int c = 0; c < 3; ++c) {
        double mean = 0, square = 0;
        for (size_t i = c; i < film.first.size(); i += 4) mean += film.first[i], square += double(film.first[i]) * film.first[i];
        const double n = film.first.size() / 4.0, smooth = f.tablePixels()[4 * (24 * 64 + 32) + c];
        mean /= n;
        CHECK(std::abs(mean - smooth) < 2, "channel %d: %g in the close-up, %g on the table", c, mean, smooth);
        CHECK(square / n - mean * mean > 1, "no grain in channel %d", c);
      }
    }
    Darkroom empty(e);
    bool refused = false;
    try { empty.lightTable(r, 96); } catch (const std::runtime_error&) { refused = true; }
    CHECK(refused);
  }
  // --- the daylight film
  {
    const Files files = readProfileDir(argv[1]);
    const Engine day(loadProfiles(files, true, kDay), calibrationFromJson(files.at(calibrationFile(kDay))));
    const Calibration again = Engine::calibrate(loadProfiles(files, false, kDay));
    CHECK(std::abs(again.exposureLog10 - day.calibration().exposureLog10) < 1e-9 && std::abs(again.filterCMY[2] - day.calibration().filterCMY[2]) < 1e-9, "the stored calibration is out of date");
    for (double ev = -5; ev <= 5; ev += 0.5) {  // greys in daylight stay grey
      const Vec3 v = day.display(day.printXYZ(day.develop({1, 1, 1}, ev, "normal"), 0, {0, 0, 0}), Display::Optimised);
      CHECK(*std::max_element(v.begin(), v.end()) - *std::min_element(v.begin(), v.end()) < 0.02, "grey at %g: %g %g %g", ev, v[0], v[1], v[2]);
    }
    const GrainModel fine(day.profiles()), coarse(e.profiles());
    CHECK(fine.worstError() < 0.02, "%g", fine.worstError());
    for (int c = 0; c < 3; ++c)
      for (double at : {-0.9, 0.0, 0.9}) CHECK(fine.variance(c, at, "normal") < 0.7 * coarse.variance(c, at, "normal"), "layer %d at %g", c, at);
    // One darkroom with both films. Going to the other and back changes nothing.
    std::vector<uint8_t> ramp(96 * 64 * 4, 255);
    for (int i = 0; i < 96 * 64; ++i)
      for (int c = 0; c < 3; ++c) ramp[4 * i + c] = uint8_t((i % 96) * (c == 1 ? 2.6 : 2));
    Darkroom both(files), one(e);
    both.openPicture(ramp.data(), 96, 64), one.openPicture(ramp.data(), 96, 64);
    Json n = recipe(), d = recipe();
    d["stock"] = "day-160d@1", d["source"]["balance"] = "daylight", d["print"]["calibration"] = "print-calibration-day-160d@1";
    const Json first = both.render(n, 96), other = both.render(d, 96);
    const std::vector<uint8_t> film = (both.lightTable(d, 96), both.tablePixels());
    CHECK(first["printPixels"] == one.render(n, 96)["printPixels"] && other["printPixels"] != first["printPixels"] && other["negative"] != first["negative"]);
    CHECK(both.render(n, 96)["printPixels"] == first["printPixels"] && both.render(d, 96)["printPixels"] == other["printPixels"]);
    both.lightTable(n, 96);
    CHECK(both.tablePixels() != film && (both.lightTable(d, 96), both.tablePixels()) == film);
    // Light of the balance it is made for comes out neutral, and lamps come out warm.
    auto cast = [&](const Json& r, double kelvin) {
      const Engine& x = r["stock"] == "day-160d@1" ? day : e;
      Spectrum s{};
      for (int i = 0; i < kBands; ++i) { const double w = (380 + 5 * i) * 1e-9; s[i] = std::pow(w, -5) / (std::exp(1.4387769e-2 / (w * kelvin)) - 1); }
      Vec3 h = x.layerExposure(s);
      const double g = h[1];
      for (double& v : h) v /= g;
      const Vec3 v = x.display(x.printXYZ(x.develop(h, 0, "normal"), 0, {0, 0, 0}), Display::Optimised);
      return v[0] - v[2];
    };
    CHECK(std::abs(cast(d, 5500)) < 0.01 && cast(d, 3200) > 0.15 && cast(n, 5500) < -0.15, "%g %g %g", cast(d, 5500), cast(d, 3200), cast(n, 5500));
    Json mixed = d;
    mixed["source"]["balance"] = "tungsten";
    CHECK(failure([&] { parseRecipe(mixed); }).find("source.balance") != std::string::npos);
    CHECK(failure([&] { one.render(d, 96); }).find("not loaded") != std::string::npos);
  }
  // --- marks where detail is missing
  {
    constexpr int W = 128, H = 64;  // a grey ramp, with a part the camera lost at the bright end
    std::vector<uint8_t> ramp(W * H * 4, 255);
    for (int i = 0; i < W * H; ++i)
      for (int c = 0; c < 3; ++c) ramp[4 * i + c] = uint8_t(i % W >= 120 ? 255 : (i % W) * 2);
    Darkroom m(e), untouched(e);
    m.openPicture(ramp.data(), W, H), untouched.openPicture(ramp.data(), W, H);
    auto with = [&](double film, double print) {
      Json r = recipe();
      r["source"]["balance"] = "as-shot", r["exposureEV"] = film, r["print"]["exposureEV"] = print;
      return r;
    };
    auto shares = [&](double film, double print) { return m.marks(with(film, print), W)["shares"]; };
    const Json shown = m.render(with(0, 0), W);
    const std::vector<uint8_t> printed = m.pixels();
    for (double film : {-3.0, 0.0, 3.0})
      for (double print : {-2.0, 0.0, 2.0}) CHECK(std::abs(shares(film, print)["camera"].get<double>() - 8.0 / W) < 1e-9, "settings changed what the camera lost");
    double white = 1, black = -1;
    for (double print = -3; print <= 3; print += 0.5) {
      const Json s = shares(2, print);
      CHECK(s["white"] <= white && s["black"] >= black, "at %g: %s", print, s.dump().c_str());
      white = s["white"], black = s["black"];
    }
    CHECK(shares(3, -2)["white"] > 0.2 && shares(3, 2)["white"] < 0.05, "%s %s", shares(3, -2).dump().c_str(), shares(3, 2).dump().c_str());
    CHECK(shares(-3, 2)["black"] > 0.1 && shares(1, -1)["black"] < 0.05, "%s %s", shares(-3, 2).dump().c_str(), shares(1, -1).dump().c_str());
    // The marks agree with the print itself, and leave it alone.
    for (auto [film, print] : {std::pair{3.0, -1.0}, {-3.0, 1.5}}) {
      untouched.setPreviewGrain(false);
      untouched.render(with(film, print), W);
      m.marks(with(film, print), W);
      for (int x = 0; x < 119; ++x) {
        const uint8_t* p = &untouched.pixels()[4 * (32 * W + x)];
        const int mark = m.markPixels()[32 * W + x], low = std::min({p[0], p[1], p[2]}), high = std::max({p[0], p[1], p[2]});
        CHECK(mark != Darkroom::kPrintWhite || low >= 251, "%d marked white", low);
        CHECK(mark != Darkroom::kPrintBlack || high <= 4, "%d marked black", high);
        CHECK(mark || (low < 254 && high > 1), "%d to %d not marked", low, high);
      }
    }
    CHECK(m.pixels() == printed && m.render(with(0, 0), W)["printPixels"] == shown["printPixels"]);
    Darkroom empty(e);
    CHECK(failure([&] { empty.marks(recipe(), W); }).find("Open a photograph") != std::string::npos);
  }
  // --- the vivid variant: greys as before, colours stronger, the same negative for no other reason
  {
    auto patch = [&](std::array<int, 3> rgb, const char* stock, double ev) {
      std::vector<uint8_t> flat(64 * 64 * 4, 255);
      for (size_t i = 0; i < flat.size(); ++i)
        if (i % 4 < 3) flat[i] = uint8_t(rgb[i % 4]);
      Darkroom v(e);
      v.setPreviewGrain(false);
      v.openPicture(flat.data(), 64, 64);
      Json r = recipe();
      r["source"]["balance"] = "as-shot", r["stock"] = stock, r["exposureEV"] = ev;
      v.render(r, 64);
      const uint8_t* p = &v.pixels()[4 * (32 * 64 + 32)];
      return std::array<int, 3>{p[0], p[1], p[2]};
    };
    for (double ev : {-2.0, 0.0, 2.0})
      for (int level : {20, 118, 220}) {
        const auto a = patch({level, level, level}, "night-500t@1", ev), b = patch({level, level, level}, "night-500t-vivid@1", ev);
        for (int c = 0; c < 3; ++c) CHECK(std::abs(a[c] - b[c]) <= 1, "grey %d at %g: %d became %d", level, ev, a[c], b[c]);
      }
    for (auto colour : {std::array<int, 3>{190, 50, 50}, {50, 90, 190}, {60, 150, 70}}) {
      const auto a = patch(colour, "night-500t@1", 0), b = patch(colour, "night-500t-vivid@1", 0);
      auto range = [](const auto& p) { return *std::max_element(p.begin(), p.end()) - *std::min_element(p.begin(), p.end()); };
      CHECK(range(b) > range(a) + 5, "%d against %d", range(b), range(a));
    }
  }
  // --- recipes with mistakes name the field
  auto bad = [&](const char* pointer, Json value, const char* expect) {
    Json r = recipe();
    r[Json::json_pointer(pointer)] = value;
    std::string got = failure([&] { parseRecipe(r); });
    CHECK(got.find(expect) != std::string::npos, "%s -> %s", pointer, got.c_str());
  };
  bad("/exposureEV", 9, "exposureEV");
  bad("/exposureEV", "1", "exposureEV");
  bad("/print/filterCMY", {0, 0}, "print.filterCMY");
  bad("/print/filterCMY", {0, 0, nullptr}, "print.filterCMY");
  bad("/stock", "kodak", "stock");
  bad("/schemaVersion", 2, "schemaVersion");
  bad("/reconstruction/highlights", "magic", "reconstruction.highlights");
  bad("/reconstruction/noise", "some", "reconstruction.noise");
  bad("/process", "push-two", "process");
  bad("/seed", 1.5, "seed");
  bad("/seed", -1, "seed");
  bad("/print", 3, "print");
  CHECK(!failure([] { parseRecipe(Json::array()); }).empty());

  // --- a real night photograph
  auto bytes = slurp(raws + "/hdrplus-0006_20160721_220618_556-merged.dng");
  Darkroom one(e), two(e);
  Json m = one.open(bytes.data(), bytes.size());
  CHECK(m["ok"] == true, "%s", m.dump().c_str());
  Json a = one.render(recipe(), 1024);
  std::printf("campfire: %s\n", a.dump().c_str());
  CHECK(a["width"] == 1024);
  two.open(bytes.data(), bytes.size());
  CHECK(two.render(recipe(), 1024)["printPixels"] == a["printPixels"], "print is not reproducible");
  CHECK(one.open(bytes.data(), bytes.size() / 2)["ok"] == false);
  CHECK(one.render(recipe(), 1024)["printPixels"] == a["printPixels"], "a failed open must keep the photo");
  return report();
}
