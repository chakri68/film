#include <cmath>
#include <limits>

#include "check.hpp"
#include "engine.hpp"
#include "files.hpp"
using namespace darkroom;

static bool names(const std::vector<std::string>& p, const std::string& text) {
  for (auto& s : p)
    if (s.find(text) != std::string::npos) return true;
  return false;
}

int main(int argc, char** argv) {
  const Files files = readProfileDir(argc > 1 ? argv[1] : "profiles");
  // --- profiles
  for (auto& p : validateProfiles(files, true)) CHECK(false, "%s", p.c_str());
  {
    Files f = files;
    f["night-500t.json"]["newThing"] = 3;
    CHECK(names(validateProfiles(f, true), "night-500t.json /newThing: no provenance"));
    f = files;
    f["colour-paper.json"]["wavelengths"]["step"] = 10;
    CHECK(names(validateProfiles(f, true), "colour-paper.json /wavelengths"));
    f = files;
    f["enlarger.json"]["lamp"][3] = std::numeric_limits<double>::quiet_NaN();
    CHECK(names(validateProfiles(f, true), "enlarger.json /lamp/3: value is not finite"));
    f = files;
    f["profile-provenance.json"]["files"]["enlarger.json"][1]["class"] = "guess";
    CHECK(names(validateProfiles(f, true), "unknown provenance class 'guess'"));
    f = files;
    f["night-500t.json"]["dye"][0].erase(0);
    CHECK(names(validateProfiles(f, true), "night-500t.json /dye"));
    f = files;
    f.erase("print-calibration.json");
    CHECK(names(validateProfiles(f, true), "print-calibration.json: file is missing"));
  }
  // --- density
  CHECK(std::abs(transmission(1) - 0.1) < 1e-5);
  CHECK(std::abs(transmission(2) - 0.01) < 1e-5);

  // --- calibration
  const Profiles p = loadProfiles(files, true);
  const Calibration stored = calibrationFromJson(files.at("print-calibration.json"));
  const Calibration fresh = Engine::calibrate(p);
  CHECK(std::abs(stored.exposureLog10 - fresh.exposureLog10) < 1e-6, "stored calibration is stale");
  for (int i = 0; i < 3; ++i) CHECK(std::abs(stored.filterCMY[i] - fresh.filterCMY[i]) < 1e-6);
  Engine e(p, stored);
  const Vec3 grey = e.layerExposure(e.greyPatch());
  for (double h : grey) CHECK(std::abs(h - 1) < 1e-9);
  const Vec3 aim = e.printXYZ(e.develop(grey, 0, "normal"), 0, {0, 0, 0});
  for (int i = 0; i < 3; ++i) CHECK(std::abs(aim[i] / stored.paperWhiteXYZ[i] - 0.18) < 1e-5, "%g", aim[i]);

  // --- wedge
  for (const char* process : {"normal", "push-one", "pull-one"}) {
    Json w = wedge(e, process);
    CHECK(w.size() == 33);
    for (size_t i = 1; i < w.size(); ++i) {
      double lo = w[i - 1]["ev"], hi = w[i]["ev"];
      if (i >= 2) CHECK(std::abs(w[i]["exposure"].get<double>() / w[i - 2]["exposure"].get<double>() - 2) < 1e-12);
      bool usable = lo * std::log10(2) >= p.usableLogH[0] && hi * std::log10(2) <= p.usableLogH[1];
      for (int c = 0; c < 3; ++c) {
        double step = w[i]["negativeDensity"][c].get<double>() - w[i - 1]["negativeDensity"][c].get<double>();
        CHECK(step >= 0, "%s %g", process, hi);
        if (usable) CHECK(step > 0.01, "%s ev %g step %g", process, hi, step);
      }
      CHECK(w[i]["printY"].get<double>() >= w[i - 1]["printY"].get<double>() - 1e-12, "%s %g", process, hi);
    }
  }
  // --- print controls
  double last = 1;
  for (double ev = -2; ev <= 2; ev += 0.5) {
    double y = e.printXYZ(e.develop(grey, 0, "normal"), ev, {0, 0, 0})[1];
    CHECK(y < last, "more print exposure must darken, ev %g", ev);
    last = y;
  }
  // Pushing changes the print and leaves the baseline alone.
  const double normalUnder = e.printXYZ(e.develop(grey, -1, "normal"), 0, {0, 0, 0})[1];
  const double pushed = e.printXYZ(e.develop(grey, -1, "push-one"), 0, {0, 0, 0})[1];
  CHECK(pushed > normalUnder, "push %g normal %g", pushed, normalUnder);
  CHECK(e.calibration().exposureLog10 == stored.exposureLog10);

  // --- display
  for (int i = 0; i < 3; ++i) {
    CHECK(std::abs(e.display(stored.paperWhiteXYZ, Display::Optimised)[i] - 1) < 1e-3);
    CHECK(e.display(stored.paperBlackXYZ, Display::Optimised)[i] < 0.03, "%g", e.display(stored.paperBlackXYZ, Display::Optimised)[i]);
  }
  CHECK(e.display(stored.paperBlackXYZ, Display::Proof)[1] > 0.05);
  // The normal wedge stays close to neutral from -2 to +2 stops.
  for (double ev = -2; ev <= 2; ev += 0.5) {
    Vec3 v = e.display(e.printXYZ(e.develop(grey, ev, "normal"), 0, {0, 0, 0}), Display::Optimised);
    double spread = std::max({v[0], v[1], v[2]}) - std::min({v[0], v[1], v[2]});
    CHECK(spread < 0.02, "ev %g spread %g", ev, spread);
  }
  const Vec3 g = e.display(aim, Display::Optimised);
  CHECK(std::abs(g[0] - g[1]) < 2e-3 && std::abs(g[1] - g[2]) < 2e-3, "%g %g %g", g[0], g[1], g[2]);
  return report();
}
