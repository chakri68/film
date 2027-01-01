#pragma once
#include <functional>

#include "profiles.hpp"
#include "scene.hpp"

namespace darkroom {
enum class Display { Optimised, Proof };

double transmission(double density);  // 10^-density

// Rounding to 8 bits leaves bands where there is too little grain to hide them, in deep shadow and next to paper white.
// Each pixel instead rounds down after adding its own amount, 0 to just under 1, so averages are right and whole values stay.
// The amounts follow the R2 sequence, which spreads evenly, by the position in the whole frame, so tiles fit together.
inline uint32_t ditherAt(int x, int y, int channel) { return uint32_t(x) * 3242174889u + uint32_t(y) * 2447445414u + uint32_t(channel) * 1431655765u; }
constexpr float kDitherUnit = 1 / 65536.f;  // times the upper 16 bits, few enough that 255 and the amount stay below 256 in a float

// Dye amounts to encoded display RGB, sampled from a spectral model on a grid.
struct PrintTransform {
  int n = 0;
  Vec3 low{}, scale{};
  std::vector<float> grid;  // n^3 x 3, and one unused value
  void apply(const float* dyes, float* rgb) const;
  void apply(const float* dyes, uint8_t* rgba, int width, int height) const;  // the same for a picture, as dithered 8 bits
};
// One spot on its way through the enlarger and paper.
struct PrintTrace {
  Vec3 logH{};  // log10 exposure of the paper layers, on the axis of their curves
  Vec3 dye{};   // amount formed
  Vec3 xyz{};   // D50, diffuser Y = 1
};
struct LayerFit {
  Mat matrix{};  // unadapted XYZ (diffuser Y = 1) to layer exposure
  double rmsStops = 0, worstStops = 0;
};

// Spectral point pipeline. No scatter or grain yet.
class Engine {
 public:
  Engine(Profiles p, Calibration c);  // use a stored calibration
  static Calibration calibrate(const Profiles& p);

  Spectrum greyPatch() const;  // 18% grey under the stock's balance illuminant
  Vec3 layerExposure(const Spectrum& scene) const;  // 1 = 18% grey
  Vec3 develop(const Vec3& exposure, double ev, const std::string& process) const;  // dye amounts
  double negativeDensity(const Vec3& dyes, int channel) const;  // peak-of-dye readout, base included
  Vec3 printXYZ(const Vec3& dyes, double evOffset, const Vec3& cmyOffset) const;  // D50, diffuser Y = 1
  PrintTrace trace(const Vec3& dyes, double evOffset, const Vec3& cmyOffset) const;
  Vec3 display(const Vec3& xyz, Display mode) const;  // encoded sRGB, 0-1
  // The same before clamping; out-of-range values continue smoothly so they can be interpolated.
  Vec3 displayUnclamped(const Vec3& xyz, Display mode) const;
  PrintTransform printTransform(double evOffset, const Vec3& cmyOffset, Display mode, const std::string& process, int n = 33) const;
  // The negative itself on a D50 light table, without inversion or any correction: bare light is white.
  Vec3 lightTable(const Vec3& dyes) const;  // D50 XYZ, bare light Y = 1
  PrintTransform lightTableTransform(const std::string& process, int n = 33) const;
  const LayerFit& layerFit() const { return fit_; }
  Vec balanceWhite() const;  // XYZ of the stock's balance illuminant, Y = 1
  const Calibration& calibration() const { return cal_; }
  const Profiles& profiles() const { return p_; }

 private:
  explicit Engine(Profiles p);
  PrintTrace printAbsolute(const Vec3& dyes, double log10E, const Vec3& cmy) const;
  Vec3 reflect(const Vec3& paperDyes) const;
  LayerFit fitLayers() const;
  LayerFit fit_;
  std::vector<double> paperTable_;  // transmission of each paper dye by amount and wavelength
  double paperStep_ = 1;
  Profiles p_;
  Calibration cal_;
  Vec3 greyNorm_{}, paperNorm_{}, d50White_{};
  double yNorm_ = 1;
};

Json wedge(const Engine& e, const std::string& process);

}  // namespace darkroom
