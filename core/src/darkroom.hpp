#pragma once
#include "decoder.hpp"
#include "engine.hpp"

namespace darkroom {
struct Recipe {
  bool asShot = false;
  bool estimated = true;
  double maxExtensionEV = 3;
  double exposureEV = 0;
  std::string process = "normal";
  double printEV = 0;
  Vec3 cmy{};
  Display display = Display::Optimised;
};
// Checks every field used by this version. Throws std::runtime_error naming the bad one.
Recipe parseRecipe(const Json& j);

// One open photograph. Each stage is kept under a key of the inputs that affect it.
class Darkroom {
 public:
  explicit Darkroom(Engine engine) : engine_(std::move(engine)) {}
  Json open(const uint8_t* data, size_t size);  // the decoder manifest; the old photo stays on failure
  Json openPicture(const uint8_t* rgba, int width, int height);  // finished sRGB picture, approximate
  void setScene(Scene s, std::string id);
  // Renders at most longEdge pixels on the long side, never enlarging.
  // Returns {width, height, negative, negativePixels, print, computed, milliseconds, ...}.
  // A draft samples the print model more coarsely, for use while a control is moving.
  Json render(const Json& recipe, int longEdge, bool draft = false);
  const std::vector<uint8_t>& pixels() const { return pixels_; }  // RGBA
  const std::vector<float>& layers() const { return layers_; }
  const std::vector<float>& negative() const { return negative_; }
  const Engine& engine() const { return engine_; }
  const Decoded& decoded() const { return decoded_; }

 private:
  void buildLayers(const Recipe& r);
  void scatter();
  Engine engine_;
  Decoded decoded_;
  Scene scene_;
  std::string sceneId_, extensionKey_, layersKey_, negativeKey_, transformKey_, pixelsKey_, negativePixels_;
  std::vector<Extension> extension_;
  std::vector<float> layers_, negative_;
  PrintTransform transform_;
  std::vector<uint8_t> pixels_;
  int width_ = 0, height_ = 0;
  double addedEnergy_ = 0, negativeShare_ = 0;
};
std::string fingerprint(const void* data, size_t bytes);  // 64-bit FNV-1a, for identity only
}  // namespace darkroom
