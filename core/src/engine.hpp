#pragma once
#include <functional>

#include "profiles.hpp"

namespace darkroom {
enum class Display { Optimised, Proof };

double transmission(double density);  // 10^-density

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
  Vec3 display(const Vec3& xyz, Display mode) const;  // encoded sRGB, 0-1
  const Calibration& calibration() const { return cal_; }
  const Profiles& profiles() const { return p_; }

 private:
  explicit Engine(Profiles p);
  Vec3 printAbsolute(const Vec3& dyes, double log10E, const Vec3& cmy) const;
  Vec3 reflect(const Vec3& paperDyes) const;
  Profiles p_;
  Calibration cal_;
  Vec3 greyNorm_{}, paperNorm_{}, d50White_{};
  double yNorm_ = 1;
};

Json wedge(const Engine& e, const std::string& process);

struct FrameStats {
  double seconds = 0;
  double tileSeconds = 0;
  size_t bufferBytes = 0;
  double checksum = 0;
  int tiles = 0;
};
// Feasibility load: a synthetic frame through the point pipeline in 256 px tiles while
// holding every full-size buffer that the real renderer is planned to hold.
FrameStats renderSyntheticFrame(const Engine& e, int width, int height);
}  // namespace darkroom
