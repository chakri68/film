#pragma once
#include "engine.hpp"

namespace darkroom {
// Layer exposures from tristimulus values by way of a plausible spectrum: the balance illuminant
// times exp(quadratic in wavelength), which is positive, smooth and exact for the illuminant.
// Three numbers cannot fix a spectrum, so lamps with narrow lines stay uncertain. The spectrum
// scales with the light, so its layer exposures only need a table over chromaticity.
class SpectralLight {
 public:
  explicit SpectralLight(const Engine& e);
  // False when the colour lies outside what the model can fit; it is then moved towards white.
  bool apply(const float* xyz, float* layers) const;
  static constexpr int kSide = 257;

 private:
  static constexpr float kMaxX = 0.8f, kMaxY = 0.9f;
  struct Node {
    std::array<float, 3> layers{};  // per unit X + Y + Z
    bool fitted = false;
  };
  std::vector<Node> nodes_;
  float whiteX_ = 0, whiteY_ = 0;
};
}  // namespace darkroom
