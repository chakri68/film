#pragma once
#include <cmath>

#include "profiles.hpp"

namespace darkroom {
constexpr double kGrainCellUm = 16;  // film cells that seed the grains; never tied to pixels or tiles

// Where a class is denser than this per generator cell, far more than can be told apart, only a part f of its grains is
// drawn, each with 1 / sqrt(f) of the dye, and 1 - sqrt(f) of the dye is laid down evenly. Mean and variance stay exact.
constexpr double kMostGrains = 500;

// Grains sharing one sensitivity and mean size.
struct GrainClass {
  double logH = 0;     // log10 exposure at which half of them become developable
  double perUm2 = 0;   // grains drawn, developed or not
  double dye = 0;      // mean dye per developed grain, amount x um^2, before sharing the supply
  double drawn = 1;    // part of the dye that is drawn as grains, see kMostGrains; the rest is smooth
  double starved = 0;  // how far the dye supply falls short once all of them want it, see share()
  double radius = 0;   // mean dye cloud half-width, um, at normal development
  std::map<std::string, float> develops;  // chance that a developable grain develops, by process
};
// Fitted once so that the average over many grains follows the characteristic curves.
class GrainModel {
 public:
  GrainModel() = default;
  explicit GrainModel(const Profiles& p);
  float activation(float relativeLogH) const {  // chance of becoming developable
    float t = (relativeLogH - kLow) * kPerUnit;
    if (t <= 0) return 0;
    if (t >= kSteps) return table_[kSteps];
    const int i = int(t);
    return table_[i] + (t - i) * (table_[i + 1] - table_[i]);
  }
  // Grains of one class draw on the same limited dye supply. The more of them are developable, the less each gets:
  // together they form (1 - exp(-starved x activation)) / starved instead of activation. So fast, large grains show
  // in the shadows and even out where there is more light.
  static double share(double starved, double activation) {
    const double z = starved * activation;
    return z < 1e-6 ? 1 : (1 - std::exp(-z)) / z;
  }
  double mean(int layer, double logH, const std::string& process) const;      // dye amount above fog
  double smooth(int layer, double logH, const std::string& process) const;    // the part of mean() without grains
  double variance(int layer, double logH, const std::string& process) const;  // times area, amount^2 x um^2
  double cloudSigma(int layer, const std::string& process) const;  // typical spread of a dye cloud along one axis, um
  double worstError() const { return worst_; }  // of the mean against the curves, dye amount
  double maxRadius() const { return maxRadius_; }  // over every process
  std::array<std::vector<GrainClass>, 3> layers;
  std::array<float, 64> radiusFactor{}, dyeFactor{};  // spread of sizes within a class, equal chances

 private:
  static constexpr float kLow = -4, kPerUnit = 256;
  static constexpr int kSteps = 1536;
  std::array<float, kSteps + 2> table_{};
  double worst_ = 0, maxRadius_ = 0, dyeSquare_ = 1;
};

// log10 exposure at pixel centres of one layer, read between pixels along straight lines.
struct LightPlane {
  int width = 0, height = 0;
  int left = 0, top = 0;  // place of the first sample in the whole frame, in pixels
  double pitch = 1;       // um per pixel
  std::vector<float> logH;
  float at(float x, float y) const;
  std::array<float, 2> range(double x0, double y0, double x1, double y1) const;  // bounds at() in the box
};
// Dye amounts averaged over square cells.
struct DyePlane {
  int width = 0, height = 0;
  double x0 = 0, y0 = 0, cell = 1;  // um, outer corner of the first cell
  std::vector<float> dye;
};
struct Grain {
  float x, y, radius, dye;
  uint64_t id;
};
// Adds every developed grain that touches the plane. `seen` is for tests.
void depositGrains(const GrainModel& m, const std::string& process, double cloudScale, int layer, uint32_t seed,
                   const LightPlane& light, DyePlane& out, std::vector<Grain>* seen = nullptr);
// Grain seen in pixels far larger than a grain, where only the sum over many matters. Values average 0
// with a variance near 1 before softening, three layers per pixel, and depend only on the seed and size, so
// the pattern stays put while settings change. `sigmaUm` softens each layer as clouds and lens do.
// The same idea at any place of a full-size print, so that tiles fit together: one value, average 0 and variance 1.
float noiseAt(uint32_t seed, int layer, int x, int y);
std::vector<float> coarseGrain(uint32_t seed, int width, int height, double pitch, const std::array<double, 3>& sigmaUm);
}  // namespace darkroom
