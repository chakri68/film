#pragma once
#include <array>
#include <cstdint>
#include <vector>

namespace darkroom {
using Vec = std::array<double, 3>;
using Mat = std::array<Vec, 3>;
Mat multiply(const Mat& a, const Mat& b);
Vec multiply(const Mat& a, const Vec& v);
Mat inverse(const Mat& m);  // throws std::runtime_error when singular
Mat adaptation(const Vec& fromWhite, const Vec& toWhite);  // Bradford

// Extra brightness stored beside a finished picture (Ultra HDR), usually at lower resolution.
struct GainMap {
  int width = 0, height = 0;
  std::vector<float> stops;              // added to the plain picture; 0 leaves it alone
  float offsetPlain = 0, offsetHdr = 0;  // recovered = (plain + offsetPlain) * 2^stops - offsetHdr
  float at(float x, float y) const;      // x and y from 0 to 1, read between samples
  // Makes the gain of the least brightened tenth none, so that the exposure of plain places stays, even under a large bright sky.
  void balance();
};
// How much a sensor's readings vary by chance: variance = perLight x value + floor, before lens shading was corrected.
struct Noise {
  bool known = false;
  Vec perLight{}, floor{};
  GainMap shading;  // the correction applied since, in stops; empty for none
};
// Upright scene-linear camera RGB. 1.0 in the brightest neutral channel is sensor white.
struct Scene {
  int width = 0, height = 0;
  std::vector<float> rgb;      // 3 per pixel, signed, gain-mapped, not white balanced
  std::vector<uint8_t> clip;   // bit c set when channel c rests on a clipped sample
  Vec neutral{1, 1, 1};        // camera response to the as-shot white, brightest channel 1
  Mat toXyz{};                 // camera RGB to XYZ, not adapted; neutral has Y = 1
  double baselineEV = 0;
  bool finished = false;       // from a finished picture, whose brightest values are only roughly right
  GainMap gain;                // already applied to rgb; empty for most pictures
  Noise noise;
  double umPerPixel() const;   // on a 36 x 24 mm gate, contain fit
};
// Approximate scene from a finished 8-bit sRGB picture (RGBA). The tone curve, colour changes and
// clipping already baked into such a file cannot be undone; this only reverses the sRGB encoding.
// Display P3 pictures keep their wider colours. A gain map puts back highlights the picture flattened.
enum class Primaries { Srgb, DisplayP3 };
Scene sceneFromPicture(const uint8_t* rgba, int width, int height, Primaries primaries = Primaries::Srgb, GainMap gain = {});
std::array<double, 2> gateMm(int width, int height);  // exposed width, height

enum class Site : uint8_t { R, G, B };
// Edge-following demosaicing with mirrored borders. `neutral` is the camera's response to white.
// The mosaic is used as working space and is not usable afterwards.
void demosaic(std::vector<float>& mosaic, const std::vector<uint8_t>& clipped, const std::array<Site, 4>& cfa, const Vec& neutral,
              int width, int height, std::vector<float>& rgb, std::vector<uint8_t>& clip);

// The picture with sensor noise reduced, as `rgb`. Each pixel moves towards the average around it by as much as noise
// alone explains the variation there, so edges and texture stay. Averages are kept, and clipped samples are left alone.
std::vector<float> reduceNoise(const Scene& s);

// Estimated light for one clipped pixel, replacing the recorded camera RGB.
struct Extension {
  uint32_t pixel;
  std::array<float, 3> rgb;
};
// Partly clipped channels follow the surviving ones and the colour of nearby unclipped light.
// Fully clipped areas rise smoothly inward from their edge. Never lowers a value and never
// raises one by more than capEV stops. Recorded data is left alone. In a finished picture, values
// just short of clipping are treated as partly clipped.
std::vector<Extension> extendHighlights(const Scene& s, double capEV);
}  // namespace darkroom
