#include "profiles.hpp"

#include <algorithm>
#include <cmath>
#include <set>
#include <stdexcept>

namespace darkroom {
namespace {
const char* kPaper = "colour-paper.json";
const char* kEnlarger = "enlarger.json";
const char* kDeveloper = "developer.json";
const char* kProvenance = "profile-provenance.json";
const char* kObserver = "observer-d50.json";

void numericLeaves(const Json& j, const std::string& path, std::vector<std::string>& out,
                   std::vector<std::string>& bad) {
  if (j.is_object()) {
    for (auto& [k, v] : j.items()) numericLeaves(v, path + "/" + k, out, bad);
  } else if (j.is_array()) {
    for (size_t i = 0; i < j.size(); ++i) numericLeaves(j[i], path + "/" + std::to_string(i), out, bad);
  } else if (j.is_number()) {
    out.push_back(path);
    if (!std::isfinite(j.get<double>())) bad.push_back(path);
  } else if (j.is_null()) {
    bad.push_back(path);  // JSON writers turn NaN and infinity into null
  }
}
bool covers(const std::string& prefix, const std::string& path) {
  return path == prefix || path.rfind(prefix + "/", 0) == 0;
}
Spectrum spectrum(const Json& j) {
  if (!j.is_array() || j.size() != kBands) throw std::runtime_error("spectrum must have 81 values");
  Spectrum s{};
  for (int i = 0; i < kBands; ++i) s[i] = j[i].get<double>();
  return s;
}
std::array<Spectrum, 3> spectra(const Json& j) {
  if (!j.is_array() || j.size() != 3) throw std::runtime_error("expected three spectra");
  return {spectrum(j[0]), spectrum(j[1]), spectrum(j[2])};
}
Vec3 vec3(const Json& j) {
  if (!j.is_array() || j.size() != 3) throw std::runtime_error("expected three values");
  return {j[0].get<double>(), j[1].get<double>(), j[2].get<double>()};
}
Curves curves(const Json& j) {
  if (!j.is_array() || j.size() != 3) throw std::runtime_error("expected three curves");
  Curves c;
  for (int i = 0; i < 3; ++i)
    c[i] = Curve(j[i].at("logH").get<std::vector<double>>(), j[i].at("dye").get<std::vector<double>>());
  return c;
}
Profiles build(const Files& f, const std::string& stock) {
  const std::string stockFile = stock + ".json";
  const char* kStock = stockFile.c_str();
  Profiles p;
  std::string where;
  try {
    auto at = [&](const char* file, const char* key) -> const Json& {
      where = std::string(file) + " /" + key;
      return f.at(file).at(key);
    };
    p.filmSens = spectra(at(kStock, "sensitivity"));
    p.filmDye = spectra(at(kStock, "dye"));
    p.filmBase = spectrum(at(kStock, "base"));
    p.balanceKelvin = at(kStock, "balance").at("kelvin").get<double>();
    p.usableLogH = at(kStock, "usableLogH").get<std::array<double, 2>>();
    const Json& scatter = at(kStock, "scatter");
    p.coreSigmaUm = vec3(scatter.at("coreSigmaUm"));
    p.haloSigmaUm = vec3(scatter.at("haloSigmaUm"));
    p.haloShare = vec3(scatter.at("haloShare"));
    for (int i = 0; i < 3; ++i)
      if (p.coreSigmaUm[i] < 0 || p.haloSigmaUm[i] < 0 || p.haloShare[i] < 0 || p.haloShare[i] > 1)
        throw std::runtime_error("scatter radii must be positive and shares within 0 to 1");
    p.vividCoupling = at(kStock, "vivid").at("coupling").get<double>();
    if (!(p.vividCoupling >= 0 && p.vividCoupling <= 1)) throw std::runtime_error("coupling must be between 0 and 1");
    const Json& grain = at(kStock, "grain");
    p.grain = {grain.at("hits").get<int>(), grain.at("radiusUm").get<decltype(p.grain.radiusUm)>(),
               grain.at("dyePerGrain").get<decltype(p.grain.dyePerGrain)>(), grain.at("logSigma").get<double>(),
               grain.at("maxRadiusRatio").get<double>(), grain.at("starvation").get<std::array<double, 2>>()};
    for (double v : p.grain.starvation)
      if (!(v > 0 && v <= 20)) throw std::runtime_error("starvation must be above 0 and at most 20");
    if (p.grain.hits < 1 || p.grain.hits > 20) throw std::runtime_error("hits must be between 1 and 20");
    if (!(p.grain.logSigma >= 0 && p.grain.logSigma <= 1 && p.grain.maxRadiusRatio >= 1 && p.grain.maxRadiusRatio <= 5))
      throw std::runtime_error("grain size spread is out of range");
    for (int i = 0; i < 3; ++i)
      for (int k = 0; k < 2; ++k)  // the lower limits keep the number of grains finite
        if (!(p.grain.radiusUm[i][k] >= 0.1 && p.grain.radiusUm[i][k] <= 10 && p.grain.dyePerGrain[i][k] >= 0.001 && p.grain.dyePerGrain[i][k] <= 10))
          throw std::runtime_error("grain radius or dye is out of range");
    const Json& stockCurves = at(kStock, "curves");
    for (auto& [name, preset] : at(kDeveloper, "presets").items()) {
      where = std::string(kDeveloper) + " /presets/" + name;
      p.presets[name] = {curves(stockCurves.at(preset.at("curve").get<std::string>())), vec3(preset.at("fogDye")),
                         preset.at("experimental").get<bool>(), preset.at("developFraction").get<double>(),
                         preset.at("cloudScale").get<double>()};
      const double fraction = p.presets[name].developFraction, cloud = p.presets[name].cloudScale;
      if (!(cloud >= 0.25 && cloud <= 4)) throw std::runtime_error("cloudScale must be between 0.25 and 4");
      if (!(fraction > 0 && fraction <= 1)) throw std::runtime_error("developFraction must be in (0, 1]");
    }
    // Masking gives dyes negative lobes; the whole negative must still never emit light.
    where = std::string(kStock) + " /dye";
    for (auto& [name, preset] : p.presets)
      for (int w = 0; w < kBands; ++w) {
        double least = p.filmBase[w];
        for (int i = 0; i < 3; ++i) least += std::min(0.0, p.filmDye[i][w]) * (preset.fogDye[i] + preset.curves[i].back());
        if (least < 0) throw std::runtime_error("density falls below zero at " + std::to_string(380 + 5 * w) + " nm for " + name);
      }
    if (!p.presets.count("normal")) throw std::runtime_error("no normal preset");
    p.paperSens = spectra(at(kPaper, "sensitivity"));
    p.paperDye = spectra(at(kPaper, "dye"));
    p.paperBase = spectrum(at(kPaper, "base"));
    p.paperCurves = curves(at(kPaper, "curves"));
    p.lamp = spectrum(at(kEnlarger, "lamp"));
    const Json& filters = at(kEnlarger, "filters");
    p.filters = {spectrum(filters.at("cyan")), spectrum(filters.at("magenta")), spectrum(filters.at("yellow"))};
    p.lensSigmaUm = at(kEnlarger, "lens").at("sigmaUm").get<double>();
    if (!(p.lensSigmaUm >= 0 && p.lensSigmaUm <= 50)) throw std::runtime_error("lens blur must be between 0 and 50 um");
    p.xyzbar = spectra(at(kObserver, "xyzbar"));
    p.d50 = spectrum(at(kObserver, "d50"));
  } catch (const std::exception& e) {
    throw std::runtime_error(where + ": " + e.what());
  }
  return p;
}
}  // namespace

Curve::Curve(std::vector<double> x, std::vector<double> y) : x_(std::move(x)), y_(std::move(y)) {
  const size_t n = x_.size();
  if (n < 2 || y_.size() != n) throw std::runtime_error("curve needs matching logH and dye knots");
  std::vector<double> d(n - 1);
  for (size_t i = 0; i + 1 < n; ++i) {
    if (!(x_[i + 1] > x_[i])) throw std::runtime_error("curve logH must increase");
    if (y_[i + 1] < y_[i]) throw std::runtime_error("curve dye must not decrease");
    d[i] = (y_[i + 1] - y_[i]) / (x_[i + 1] - x_[i]);
  }
  m_.assign(n, 0);
  m_[0] = d[0];
  m_[n - 1] = d[n - 2];
  for (size_t i = 1; i + 1 < n; ++i) m_[i] = d[i - 1] * d[i] > 0 ? (d[i - 1] + d[i]) / 2 : 0;
  for (size_t i = 0; i + 1 < n; ++i) {
    if (d[i] == 0) {
      m_[i] = m_[i + 1] = 0;
      continue;
    }
    double a = m_[i] / d[i], b = m_[i + 1] / d[i], s = a * a + b * b;
    if (s > 9) {
      double t = 3 / std::sqrt(s);
      m_[i] = t * a * d[i];
      m_[i + 1] = t * b * d[i];
    }
  }
}
double Curve::operator()(double x) const {
  if (x <= x_.front()) return y_.front();
  if (x >= x_.back()) return y_.back();
  size_t i = std::upper_bound(x_.begin(), x_.end(), x) - x_.begin() - 1;
  double h = x_[i + 1] - x_[i], t = (x - x_[i]) / h, t2 = t * t, t3 = t2 * t;
  return (2 * t3 - 3 * t2 + 1) * y_[i] + (t3 - 2 * t2 + t) * h * m_[i] + (-2 * t3 + 3 * t2) * y_[i + 1] +
         (t3 - t2) * h * m_[i + 1];
}

std::string calibrationFile(const std::string& stock) { return stock == kNight ? "print-calibration.json" : "print-calibration-" + stock + ".json"; }

std::vector<std::string> validateProfiles(const Files& files, bool requireCalibration, const std::string& stock) {
  const std::string kCalibration = calibrationFile(stock);
  std::vector<std::string> problems;
  std::vector<std::string> names = {stock + ".json", kPaper, kEnlarger, kDeveloper, kProvenance, kObserver};
  if (requireCalibration) names.push_back(kCalibration);
  for (auto& n : names)
    if (!files.count(n)) problems.push_back(n + ": file is missing");
  if (!problems.empty()) return problems;

  static const std::set<std::string> classes = {"measured", "digitised", "fitted", "assumed", "artistic"};
  const Json& ledger = files.at(kProvenance).value("files", Json::object());
  for (auto& n : names) {
    if (n == kProvenance) continue;
    const Json& file = files.at(n);
    if (file.contains("wavelengths")) {
      const Json& w = file["wavelengths"];
      if (w.value("start", 0) != 380 || w.value("step", 0) != 5 || w.value("count", 0) != kBands)
        problems.push_back(n + " /wavelengths: must be 380 nm, 5 nm step, 81 samples");
    } else if (n != kDeveloper && n != kCalibration) {
      problems.push_back(n + " /wavelengths: missing");
    }
    std::vector<std::string> leaves, bad;
    numericLeaves(file, "", leaves, bad);
    for (auto& b : bad) problems.push_back(n + " " + b + ": value is not finite");
    if (n == kObserver) continue;  // published standard, carries its own source line

    std::vector<std::string> prefixes;
    for (auto& e : ledger.value(n, Json::array())) {
      std::string path = e.value("path", "");
      if (!classes.count(e.value("class", "")))
        problems.push_back(n + " " + path + ": unknown provenance class '" + e.value("class", "") + "'");
      for (const char* key : {"units", "source", "rights", "uncertainty"})
        if (e.value(key, "").empty()) problems.push_back(n + " " + path + ": provenance has no " + key);
      bool used = std::any_of(leaves.begin(), leaves.end(), [&](auto& l) { return covers(path, l); });
      if (!used) problems.push_back(n + " " + path + ": provenance entry matches no value");
      prefixes.push_back(path);
    }
    std::set<std::string> reported;
    for (auto& l : leaves) {
      if (std::any_of(prefixes.begin(), prefixes.end(), [&](auto& p) { return covers(p, l); })) continue;
      std::string top = l.substr(0, l.find('/', 1));
      if (reported.insert(top).second) problems.push_back(n + " " + top + ": no provenance entry");
    }
  }
  if (problems.empty()) {
    try {
      build(files, stock);
      if (requireCalibration) calibrationFromJson(files.at(kCalibration));
    } catch (const std::exception& e) {
      problems.push_back(e.what());
    }
  }
  return problems;
}

Profiles loadProfiles(const Files& files, bool requireCalibration, const std::string& stock) {
  auto problems = validateProfiles(files, requireCalibration, stock);
  if (!problems.empty()) {
    std::string msg = "Invalid profiles:";
    for (auto& p : problems) msg += "\n  " + p;
    throw std::runtime_error(msg);
  }
  return build(files, stock);
}

Calibration calibrationFromJson(const Json& j) {
  return {j.at("exposureLog10").get<double>(), vec3(j.at("filterCMY")),        vec3(j.at("paperWhiteXYZ")),
          vec3(j.at("paperBlackXYZ")),         j.at("maxDensity").get<double>(), j.at("residual").get<double>()};
}
Json calibrationToJson(const Calibration& c, const std::string& stock) {
  return {{"schema", "print-calibration@1"},
          {"id", stock == kNight ? "print-calibration@1" : "print-calibration-" + stock + "@1"},
          {"for", {{"stock", stock + "@1"}, {"process", "normal"}, {"enlarger", "enlarger@1"}, {"paper", "colour-paper@1"}}},
          {"aimReflectance", 0.18},
          {"exposureLog10", c.exposureLog10},
          {"filterCMY", c.filterCMY},
          {"paperWhiteXYZ", c.paperWhiteXYZ},
          {"paperBlackXYZ", c.paperBlackXYZ},
          {"maxDensity", c.maxDensity},
          {"residual", c.residual}};
}
}  // namespace darkroom
