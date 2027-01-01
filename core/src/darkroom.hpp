#pragma once
#include <functional>
#include <memory>

#include "decoder.hpp"
#include "engine.hpp"
#include "grain.hpp"
#include "light.hpp"

namespace darkroom {
struct Recipe {
  bool asShot = false;
  bool estimated = true;
  double maxExtensionEV = 3;
  bool quiet = false;  // sensor noise reduced where the file says how strong it is; recipes from before have no such field
  std::string stock = "night-500t@1";  // with its variant and version
  std::string film = kNight;
  bool vivid = false;
  double exposureEV = 0;
  std::string process = "normal";
  uint32_t seed = 84217;  // which piece of film; recipes from before grain existed have none
  double printEV = 0;
  Vec3 cmy{};
  Display display = Display::Optimised;
};
// Checks every field used by this version. Throws std::runtime_error naming the bad one.
Recipe parseRecipe(const Json& j);

// Part of the finished frame, in its pixels.
struct Region {
  int x = 0, y = 0, width = 0, height = 0;
};
struct ReferenceOptions {
  int samples = 16;     // film cells per output pixel: 1, 4, 16, 64 or 256
  bool grain = true;    // off gives the grain-free average, for comparison
  bool keepDyes = false;  // also store mean dye amounts per pixel, for measurement
  bool sixteen = false;    // also give each tile in 16 bits per channel
  bool negative = false;   // the negative on a light table in place of the print
  bool keepPixels = true;  // off when the tiles are rendered elsewhere
  bool fast = false;       // no single grains: variation of the right strength and softness instead, for prints only
};

// Everything a tile needs besides the profiles, so that another engine without the photograph can
// render it to exactly the same result.
struct FrameJob {
  Recipe recipe;
  ReferenceOptions options;
  int width = 0, height = 0;            // whole frame, output pixels
  int lightWidth = 0, lightHeight = 0;  // whole frame, pixels of light
};
struct TilePatch {
  Region tile;   // in the output frame
  Region light;  // the light around it, in the light frame
  std::vector<float> logH;  // three planes, log10 exposure with the film exposure applied
};
struct TileImage {
  std::vector<uint8_t> pixels;  // RGBA
  std::vector<uint16_t> deep;   // RGB, when asked for
  std::vector<float> dyes;
};
// What the fast path needs for one process and pixel size, made once for a job.
struct FastTables {
  static constexpr int kSteps = 4096;
  std::array<float, 3> low{}, scale{};
  std::array<std::vector<float>, 3> dye, spread;  // mean dye and its variation from pixel to pixel, by exposure
  static constexpr int kReach = 4;
  using Weights = std::array<float, kReach + 1>;  // of a pixel and of those up to four away on each side
  std::array<Weights, 3> blur{}, soften{};        // of the picture and of the variation, by layer
};
FastTables fastTables(const Profiles& p, const GrainModel& grain, const FrameJob& job);
TileImage renderFastTile(const FastTables& tables, const PrintTransform& transform, const FrameJob& job, const TilePatch& patch);
TileImage renderTile(const Profiles& p, const GrainModel& grain, const PrintTransform& transform, const FrameJob& job, const TilePatch& patch);

// One open photograph. Each stage is kept under a key of the inputs that affect it.
class Darkroom {
 public:
  explicit Darkroom(Engine night) { films_[kNight] = std::make_shared<Film>(std::move(night)); }
  explicit Darkroom(const Files& profiles);  // with every film. All but Night 500T are only built when first used
  Json open(const uint8_t* data, size_t size);  // the decoder manifest; the old photo stays on failure
  // A finished picture, approximate.
  Json openPicture(const uint8_t* rgba, int width, int height, Primaries primaries = Primaries::Srgb, GainMap gain = {});
  void setScene(Scene s, std::string id);
  // Renders at most longEdge pixels on the long side, never enlarging.
  // Returns {width, height, negative, negativePixels, print, computed, milliseconds, ...}.
  // Has grain of the right strength for its pixel size, without drawing single grains.
  // A draft samples the print model more coarsely, for use while a control is moving.
  // Sizes up to kMovingEdge and larger ones are kept apart, so a sharp print does not slow the next move of a control.
  static constexpr int kMovingEdge = 1024;
  Json render(const Json& recipe, int longEdge, bool draft = false);

  // The developed negative of that recipe as it looks on a light table, in tablePixels(). The print settings play no part.
  // Shares the negative with render() and leaves the print alone. Returns {width, height, negativePixels, computed, bareFilm}.
  Json lightTable(const Json& recipe, int longEdge);
  const std::vector<uint8_t>& tablePixels() const { return tablePixels_; }  // RGBA

  // Where detail is missing, one value for each preview pixel in markPixels(). What the camera lost comes first, as no
  // setting brings it back. Without grain, and apart from the print on screen. Returns {width, height, shares}.
  enum Mark : uint8_t { kNone, kCameraClipped, kPrintWhite, kPrintBlack };
  Json marks(const Json& recipe, int longEdge);
  const std::vector<uint8_t>& markPixels() const { return marks_; }

  // What happened at one spot of the print, x and y from 0 to 1, averaged over 5 x 5 preview pixels and
  // without grain: {light, film, paper, print, clipped, curves}. Exposures are in stops from mid grey.
  // Uses the exact spectral print model rather than the sampled one, and leaves the print on screen alone.
  Json inspect(const Json& recipe, int longEdge, double x, double y);

  // Slow path with simulated grain. Prepares a region of the frame printed at longEdge (0 for the
  // size of the photograph; more than that reads light between its pixels), then each tile can be rendered in any order, also at the same time
  // from several threads. Returns {tiles, region, width, height, ...}.
  Json beginReference(const Json& recipe, int longEdge, Region region, ReferenceOptions options = {});
  int referenceTiles() const { return job_.tiles; }
  void renderReferenceTile(int index);
  TilePatch referencePatch(int index) const;
  // For an engine that only renders tiles of someone else's job.
  void beginPatches(const Json& recipe, int width, int height, int lightWidth, int lightHeight, ReferenceOptions options);
  TileImage renderPatch(const TilePatch& patch) const;
  void endReference();  // frees the pixels and working light, so copy the pixels first
  const std::vector<uint8_t>& referencePixels() const { return job_.pixels; }  // RGBA
  const std::vector<float>& referenceDyes() const { return job_.dyes; }
  const GrainModel& grain() const { return films_.at(kNight)->grain; }
  void setPreviewGrain(bool on) {
    previewGrain_ = on;
    for (Preview& v : previews_) v.negativeKey = v.pixelsKey = "";
  }  // on unless a smooth print is wanted

  const std::vector<uint8_t>& pixels() const { return previews_[shown_].pixels; }  // RGBA
  const std::vector<float>& layers() const { return previews_[shown_].light.layers; }
  const std::vector<float>& negative() const { return previews_[shown_].negative; }
  const Engine& engine() const { return films_.at(kNight)->engine; }
  const Decoded& decoded() const { return decoded_; }

 private:
  struct Light {  // scattered layer exposures at 0 EV
    std::string key;
    int width = 0, height = 0;
    std::vector<float> layers;
    double addedEnergy = 0, outsideShare = 0;
  };
  struct Preview {
    Light light;
    std::string coarseKey, negativeKey, pixelsKey, negativePixels;
    std::vector<float> coarse, negative;
    std::vector<uint8_t> pixels;  // RGBA
  };
  struct Film {
    explicit Film(Engine e) : engine(std::move(e)), grain(engine.profiles()) {}
    Engine engine;
    GrainModel grain;
    std::shared_ptr<const SpectralLight> spectral;  // built with the first photograph; tile helpers never need it
  };
  struct Job {
    const Film* film = nullptr;
    FastTables fast;  // when asked for
    FrameJob frame;
    Region region;
    int tiles = 0, columns = 0, tileSide = 0;
    std::vector<uint8_t> pixels;
    std::vector<float> dyes;
  };
  // Brings a light stage up to date. Returns what had to be computed.
  Json prepareLight(const Recipe& r, int longEdge, Light& light);
  Preview& developPreview(const Recipe& r, int longEdge, Json& computed);
  void prepareFineTransform(const Recipe& r, bool negative);
  void buildLayers(const Recipe& r, Light& light);
  Film& filmOf(const Recipe& r);
  std::map<std::string, std::shared_ptr<Film>> films_;  // shared by copies
  std::map<std::string, std::function<Engine()>> waiting_;  // films not built yet
  Decoded decoded_;
  Scene scene_;
  std::vector<float> otherRgb_;  // the picture with noise reduced while scene_ holds it as recorded, or the other way round
  bool quiet_ = false;           // scene_ has its noise reduced
  std::string sceneId_, extensionKey_, transformKey_, fineTransformKey_;
  std::vector<Extension> extension_;
  Preview previews_[2];  // small, for moving controls, and sharp
  bool shown_ = false;   // which of them was rendered last
  Light full_;
  Job job_;
  bool previewGrain_ = true;
  std::string tableKey_;
  PrintTransform table_;
  std::string markKey_;
  PrintTransform markTransform_;
  std::vector<uint8_t> marks_;
  std::vector<uint8_t> tablePixels_;
  PrintTransform transform_, fineTransform_;  // for previews and for reference jobs
};
std::string fingerprint(const void* data, size_t bytes);  // 64-bit FNV-1a, for identity only
}  // namespace darkroom
