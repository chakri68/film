#pragma once
#include <array>
#include <map>
#include <nlohmann/json.hpp>
#include <string>
#include <vector>

namespace darkroom {
constexpr int kBands = 81;  // 380-780 nm at 5 nm
constexpr double kStep = 5.0;
using Spectrum = std::array<double, kBands>;
using Vec3 = std::array<double, 3>;
using Json = nlohmann::json;
using Files = std::map<std::string, Json>;  // file name -> parsed contents

// Monotone cubic (Fritsch-Carlson) through knots, clamped at both ends.
class Curve {
 public:
  Curve() = default;
  Curve(std::vector<double> x, std::vector<double> y);
  double operator()(double x) const;
  double front() const { return y_.front(); }
  double back() const { return y_.back(); }
  double start() const { return x_.front(); }
  double end() const { return x_.back(); }

 private:
  std::vector<double> x_, y_, m_;
};
using Curves = std::array<Curve, 3>;

struct Preset {
  Curves curves;
  Vec3 fogDye{};
  bool experimental = false;
  double developFraction = 1, cloudScale = 1;
};
// Each pair runs from the fastest grains to the slowest.
struct GrainProfile {
  int hits = 4;  // absorbed quanta needed to make a grain developable
  std::array<std::array<double, 2>, 3> radiusUm{}, dyePerGrain{};
  double logSigma = 0, maxRadiusRatio = 1;
  std::array<double, 2> starvation{1e-9, 1e-9};  // how far the dye supply falls short, see GrainModel::share()
};
struct Calibration {
  double exposureLog10 = 0;
  Vec3 filterCMY{};
  Vec3 paperWhiteXYZ{}, paperBlackXYZ{};
  double maxDensity = 0, residual = 0;
};
struct Profiles {
  std::array<Spectrum, 3> filmSens, filmDye, paperSens, paperDye, filters, xyzbar;
  Spectrum filmBase{}, paperBase{}, lamp{}, d50{};
  double balanceKelvin = 3200;
  std::array<double, 2> usableLogH{};
  Vec3 coreSigmaUm{}, haloSigmaUm{}, haloShare{};
  double vividCoupling = 0;  // how far a layer exposed more than the others holds them back, in the vivid variant
  GrainProfile grain;
  double lensSigmaUm = 0;
  std::map<std::string, Preset> presets;
  Curves paperCurves;
};

// Films go by the names of their files. Each has a print calibration of its own.
inline const std::string kNight = "night-500t", kDay = "day-160d";
std::string calibrationFile(const std::string& stock);
// Every problem found, each naming the file and field. Empty means valid.
std::vector<std::string> validateProfiles(const Files& files, bool requireCalibration, const std::string& stock = kNight);
// Throws std::runtime_error listing the problems when the set is invalid.
Profiles loadProfiles(const Files& files, bool requireCalibration = false, const std::string& stock = kNight);
Calibration calibrationFromJson(const Json& j);
Json calibrationToJson(const Calibration& c, const std::string& stock = kNight);
}  // namespace darkroom
