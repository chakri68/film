#include "decoder.hpp"

#include <algorithm>
#include <array>
#include <bit>
#include <cmath>
#include <libraw/libraw.h>
#include <memory>
#include <optional>
#include <stdexcept>

namespace darkroom {
using nlohmann::json;
namespace {
struct Failure : std::runtime_error {
  using std::runtime_error::runtime_error;
};
void onDataError(void* flag, const char*, INT64) { *static_cast<bool*>(flag) = true; }

double encode(double v) {
  v = std::clamp(v, 0.0, 1.0);
  return v <= 0.0031308 ? 12.92 * v : 1.055 * std::pow(v, 1 / 2.4) - 0.055;
}
std::string text(const char* s, size_t cap) { return std::string(s, strnlen(s, cap)); }

const Vec kD50{0.96422, 1.0, 0.82521};
double kelvinOf(const Vec& xyz) {  // McCamy
  double s = xyz[0] + xyz[1] + xyz[2], x = xyz[0] / s, y = xyz[1] / s, n = (x - 0.3320) / (0.1858 - y);
  return std::clamp(((449 * n + 3525) * n + 6823.3) * n + 5520.33, 1500.0, 25000.0);
}
double kelvinOfTag(int tag) {
  switch (tag) {
    case 17: case 3: return 2856;
    case 20: return 5503;
    case 21: return 6504;
    case 22: return 7504;
    case 23: return 5003;
    case 24: return 3200;
    default: return 0;
  }
}
struct GainMap {
  uint32_t top, left, bottom, right, plane, planes, rowPitch, colPitch, v, h, mapPlanes;
  double stepV, stepH, originV, originH;
  std::vector<float> gain;
  bool covers(int r, int c, int ch, bool mosaic) const {
    return r >= int(top) && r < int(bottom) && c >= int(left) && c < int(right) && (r - top) % rowPitch == 0 &&
           (c - left) % colPitch == 0 && (mosaic || (ch >= int(plane) && ch < int(plane + planes)));
  }
  double at(double y, double x, int ch) const {  // y, x are fractions of the active image
    double fy = std::clamp((y - originV) / stepV, 0.0, double(v - 1)), fx = std::clamp((x - originH) / stepH, 0.0, double(h - 1));
    uint32_t y0 = uint32_t(fy), x0 = uint32_t(fx), y1 = std::min(y0 + 1, v - 1), x1 = std::min(x0 + 1, h - 1);
    uint32_t p = std::min(uint32_t(std::max(0, ch - int(plane))), mapPlanes - 1);
    auto g = [&](uint32_t a, uint32_t b) { return double(gain[(size_t(a) * h + b) * mapPlanes + p]); };
    double ty = fy - y0, tx = fx - x0;
    return (1 - ty) * ((1 - tx) * g(y0, x0) + tx * g(y0, x1)) + ty * ((1 - tx) * g(y1, x0) + tx * g(y1, x1));
  }
};
GainMap readGainMap(const uint8_t* d, size_t n) {
  size_t at = 0;
  auto big = [&](int bytes) {
    if (n - at < size_t(bytes)) throw std::runtime_error("gain map is truncated");
    uint64_t v = 0;
    while (bytes--) v = v << 8 | d[at++];
    return v;
  };
  auto u32 = [&] { return uint32_t(big(4)); };
  auto f64 = [&] { return std::bit_cast<double>(big(8)); };
  GainMap g{};
  for (uint32_t* p : {&g.top, &g.left, &g.bottom, &g.right, &g.plane, &g.planes, &g.rowPitch, &g.colPitch, &g.v, &g.h}) *p = u32();
  for (double* p : {&g.stepV, &g.stepH, &g.originV, &g.originH}) *p = f64();
  g.mapPlanes = u32();
  const uint64_t count = uint64_t(g.v) * g.h * g.mapPlanes;
  if (!g.rowPitch || !g.colPitch || !count || g.v > 4096 || g.h > 4096 || g.mapPlanes > 4 || count * 4 != n - at)
    throw std::runtime_error("gain map is malformed");
  if ((g.v > 1 && !(g.stepV > 0)) || (g.h > 1 && !(g.stepH > 0))) throw std::runtime_error("gain map spacing is invalid");
  if (g.v == 1) g.stepV = 1;
  if (g.h == 1) g.stepH = 1;
  for (uint64_t i = 0; i < count; ++i) {
    float v = std::bit_cast<float>(uint32_t(big(4)));
    if (!std::isfinite(v) || v < 0) throw std::runtime_error("gain map has an invalid value");
    g.gain.push_back(v);
  }
  return g;
}

// NoiseProfile of a DNG, from any directory: LibRaw does not read it. One pair for all channels or one each.
Noise noiseOf(const uint8_t* d, size_t n) {
  Noise out;
  if (n < 8 || (d[0] != 'I' && d[0] != 'M')) return out;
  const bool little = d[0] == 'I';
  auto number = [&](size_t at, int bytes) {
    uint64_t v = 0;
    for (int i = 0; i < bytes && at + bytes <= n; ++i) v |= uint64_t(d[at + i]) << 8 * (little ? i : bytes - 1 - i);
    return v;
  };
  std::vector<size_t> todo{size_t(number(4, 4))};
  for (size_t k = 0; k < todo.size() && k < 16; ++k)
    for (size_t i = 0, count = number(todo[k], 2); i < count; ++i) {
      const size_t at = todo[k] + 2 + 12 * i;
      if (at + 12 > n) break;
      const size_t tag = number(at, 2), type = number(at + 2, 2), many = number(at + 4, 4), value = number(at + 8, 4);
      if (tag == 330)
        for (size_t j = 0; j < many && j < 16; ++j) todo.push_back(many == 1 ? value : number(value + 4 * j, 4));
      if (tag != 51041 || type != 12 || (many != 2 && many != 6) || value + 8 * many > n) continue;
      Noise found;
      found.known = true;
      for (int c = 0; c < 3; ++c) {
        const size_t pair = value + (many == 6 ? 16 * c : 0);
        found.perLight[c] = std::bit_cast<double>(number(pair, 8)), found.floor[c] = std::bit_cast<double>(number(pair + 8, 8));
        found.known = found.known && found.perLight[c] >= 0 && found.perLight[c] < 1 && found.floor[c] >= 0 && found.floor[c] < 1;
      }
      if (found.known) return found;
    }
  return out;
}

// AsShotWhiteXY from the first directory of a DNG: the colour of the light, which newer Pixels give in place of a
// neutral in camera values. LibRaw reads it but does not pass it on. Returns XYZ with Y = 1.
std::optional<Vec> whiteOf(const uint8_t* d, size_t n) {
  if (n < 8 || (d[0] != 'I' && d[0] != 'M')) return {};
  const bool little = d[0] == 'I';
  auto number = [&](size_t at, int bytes) {
    uint32_t v = 0;
    for (int i = 0; i < bytes && at + bytes <= n; ++i) v |= uint32_t(d[at + i]) << 8 * (little ? i : bytes - 1 - i);
    return v;
  };
  const size_t start = number(4, 4);
  for (uint32_t i = 0, count = number(start, 2); i < count; ++i) {
    const size_t at = start + 2 + 12 * size_t(i);
    if (at + 12 > n) return {};
    if (number(at, 2) != 50729) continue;
    const size_t values = number(at + 8, 4);
    if (number(at + 2, 2) != 5 || number(at + 4, 4) != 2 || values + 16 > n) return {};
    const double x = double(number(values, 4)) / number(values + 4, 4), y = double(number(values + 8, 4)) / number(values + 12, 4);
    if (!(x > 0.05 && y > 0.05 && x + y < 1)) return {};  // also false for 0 / 0
    return Vec{x / y, 1, (1 - x - y) / y};
  }
  return {};
}

void decode(const uint8_t* data, size_t size, Decoded& out, Scene* scene) {
  auto lr = std::make_unique<LibRaw>();
  json& m = out.manifest;
  bool damaged = false;
  lr->set_dataerror_handler(onDataError, &damaged);
  if (int rc = lr->open_buffer(data, size); rc != LIBRAW_SUCCESS)
    throw Failure(rc == LIBRAW_FILE_UNSUPPORTED ? "This is not a RAW file the decoder recognises."
                                                : std::string("The RAW file could not be opened: ") + libraw_strerror(rc));
  if (int rc = lr->unpack(); rc != LIBRAW_SUCCESS)
    throw Failure(std::string("The RAW image data could not be read: ") + libraw_strerror(rc));
  if (damaged) throw Failure("The RAW image data is damaged or incomplete.");

  const auto& id = lr->imgdata.idata;
  const auto& sz = lr->imgdata.sizes;
  const auto& col = lr->imgdata.color;
  const auto& rd = lr->imgdata.rawdata;
  json warnings = json::array(), blockers = json::array();
  const bool dng = id.dng_version != 0;

  libraw_decoder_info_t info{};
  lr->get_decoder_info(&info);
  m["decoder"] = {{"name", "LibRaw"}, {"version", LibRaw::version()}, {"function", info.decoder_name ? info.decoder_name : ""}};
  m["camera"] = {{"make", text(id.make, sizeof id.make)}, {"model", text(id.model, sizeof id.model)},
                 {"iso", lr->imgdata.other.iso_speed}, {"shutter", lr->imgdata.other.shutter}};
  if (dng)
    m["dngVersion"] = std::to_string(id.dng_version >> 24) + "." + std::to_string(id.dng_version >> 16 & 255) + "." +
                      std::to_string(id.dng_version >> 8 & 255) + "." + std::to_string(id.dng_version & 255);

  // --- layout
  const bool mosaic = rd.raw_image != nullptr;
  const bool linear = rd.color3_image || rd.color4_image;
  const bool bayer = mosaic && id.filters > 1000;
  std::string cfa;
  if (bayer)
    for (int r = 0; r < 2; ++r)
      for (int c = 0; c < 2; ++c) cfa += id.cdesc[lr->COLOR(r, c)];
  m["layout"] = {{"kind", bayer ? "bayer" : mosaic ? "other-mosaic" : linear ? "linear" : "unknown"},
                 {"cfa", cfa}, {"colours", id.colors}, {"bits", col.raw_bps}};
  if (!bayer && !linear) blockers.push_back("Sensor layout is not supported yet (only 2x2 Bayer and linear RAW).");
  if (id.colors != 3) blockers.push_back("Only three-colour sensors are supported.");
  m["sizes"] = {{"raw", {sz.raw_width, sz.raw_height}}, {"active", {sz.width, sz.height}},
                {"margins", {sz.left_margin, sz.top_margin}}, {"flip", sz.flip},
                {"oriented", sz.flip & 4 ? json{sz.height, sz.width} : json{sz.width, sz.height}}};
  if (sz.pixel_aspect != 1.0) blockers.push_back("Non-square pixels are not supported.");

  // --- levels. Effective black at a site is a constant, a per-channel and a repeating pattern term.
  // DNGs may use fractional blacks, which matter in deep shadow, so prefer those.
  const bool exact = dng && (col.dng_levels.dng_fblack > 0 || col.dng_levels.dng_fcblack[0] > 0 || col.dng_levels.dng_fcblack[6] > 0);
  auto black = [&](int r, int c, int ch) {
    if (exact) {
      const auto& f = col.dng_levels.dng_fcblack;
      const auto* dim = col.dng_levels.dng_cblack;
      double b = double(col.dng_levels.dng_fblack) + f[ch];
      if (dim[4] && dim[5]) b += f[6 + (r % dim[4]) * dim[5] + c % dim[5]];
      return b;
    }
    double b = double(col.black) + col.cblack[ch];
    if (col.cblack[4] && col.cblack[5]) b += col.cblack[6 + (r % col.cblack[4]) * col.cblack[5] + c % col.cblack[5]];
    return b;
  };
  std::array<double, 4> white;
  for (int c = 0; c < 4; ++c)
    white[c] = dng && col.dng_levels.dng_whitelevel[c] ? double(col.dng_levels.dng_whitelevel[c]) : double(col.maximum);
  json blacks = json::array();
  if (bayer)
    for (int r = 0; r < 2; ++r)
      for (int c = 0; c < 2; ++c) blacks.push_back(black(r, c, lr->COLOR(r, c)));
  else
    for (int c = 0; c < 3; ++c) blacks.push_back(black(0, 0, c));
  m["levels"] = {{"black", blacks}, {"white", {white[0], white[1], white[2]}},
                 {"baselineExposureEV", dng && std::abs(col.dng_levels.baseline_exposure) < 32 ? col.dng_levels.baseline_exposure : 0.f}};

  const Noise noise = dng ? noiseOf(data, size) : Noise{};
  m["noise"] = {{"known", noise.known}};

  // --- balance and colour
  bool asShot = col.cam_mul[0] > 0 && col.cam_mul[1] > 0 && col.cam_mul[2] > 0;
  std::array<double, 3> gain{1, 1, 1};
  if (asShot)
    for (int c = 0; c < 3; ++c) gain[c] = col.cam_mul[c] / col.cam_mul[1];
  json matrices = json::array();
  auto matrixOf = [&](int k, Mat& cal) {
    Mat a{};
    cal = {};
    double trace = 0;
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) {
        a[r][c] = col.dng_color[k].colormatrix[r][c];
        cal[r][c] = col.dng_color[k].calibration[r][c];
        if (r == c) trace += cal[r][c];
      }
    if (!(trace > 0)) cal = {{{1, 0, 0}, {0, 1, 0}, {0, 0, 1}}};
    return multiply(cal, a);
  };
  std::vector<std::pair<double, Mat>> known;  // illuminant kelvin, XYZ to camera
  std::vector<Mat> forward, unit;  // balanced camera values to XYZ (D50), and this camera against its reference
  for (int k = 0; k < 2 && dng; ++k)
    if (Mat cal, cmk = matrixOf(k, cal); std::abs(cmk[1][1]) > 0) {  // LibRaw leaves parsedfields unset here
      known.push_back({kelvinOfTag(col.dng_color[k].illuminant), cmk});
      Mat f{};
      double white = 0;  // rows of a usable one add up to D50
      for (int r = 0; r < 3; ++r)
        for (int c = 0; c < 3; ++c) f[r][c] = col.dng_color[k].forwardmatrix[r][c], white += r == 1 ? f[r][c] : 0;
      if (std::abs(white - 1) < 0.05) forward.push_back(f), unit.push_back(cal);
      json cm = json::array();
      for (int r = 0; r < 3; ++r) cm.push_back({col.dng_color[k].colormatrix[r][0], col.dng_color[k].colormatrix[r][1], col.dng_color[k].colormatrix[r][2]});
      matrices.push_back({{"illuminant", col.dng_color[k].illuminant}, {"xyzToCamera", cm},
                          {"hasForward", std::abs(col.dng_color[k].forwardmatrix[1][1]) > 0}});
    }
  double matrixSum = 0;
  for (auto& row : col.cam_xyz)
    for (float v : row) matrixSum += std::abs(v);
  if (known.empty() && matrixSum > 0) {
    Mat a{};
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) a[r][c] = col.cam_xyz[r][c];
    known.push_back({6504, a});
  }
  const bool colour = !known.empty(), two = known.size() == 2 && known[0].first > 0 && known[1].first > 0 && known[0].first != known[1].first;
  auto mixed = [&](double t, const Mat& first, const Mat& second) {  // by inverse temperature
    const double w = std::clamp((1 / t - 1 / known[1].first) / (1 / known[0].first - 1 / known[1].first), 0.0, 1.0);
    Mat a;
    for (int r = 0; r < 3; ++r)
      for (int c = 0; c < 3; ++c) a[r][c] = w * first[r][c] + (1 - w) * second[r][c];
    return a;
  };
  auto blended = [&](double t) { return two ? mixed(t, known[0].second, known[1].second) : known[0].second; };
  if (const auto light = dng && !asShot && colour ? whiteOf(data, size) : std::nullopt) {
    const Vec seen = multiply(blended(kelvinOf(*light)), *light);  // what the camera records of that light
    asShot = seen[0] > 0 && seen[1] > 0 && seen[2] > 0;
    if (asShot)
      for (int c = 0; c < 3; ++c) gain[c] = seen[1] / seen[c];
  }
  if (!asShot) warnings.push_back("No as-shot white balance. The preview uses equal gains.");
  // Camera to XYZ (D50) following the DNG colour model: find the white that the neutral implies,
  // blending the two matrices by inverse temperature, then adapt that white to D50.
  Mat toXyz{}, raw2xyz{};
  double kelvin = 0;
  const bool forwards = !forward.empty() && forward.size() == known.size();
  Vec neutral{1 / gain[0], 1, 1 / gain[2]};
  for (double top = *std::max_element(neutral.begin(), neutral.end()); double& v : neutral) v /= top;
  if (colour) {
    Mat a = known[0].second;
    if (known.size() == 2 && !two) warnings.push_back("Calibration illuminants are unusual. Only the first colour matrix is used.");
    for (int i = 0; i < 30; ++i) {
      double t = kelvinOf(multiply(inverse(a), neutral));
      bool done = std::abs(t - kelvin) < 0.01;
      kelvin = t;
      if (done || !two) break;
      a = blended(t);
    }
    Vec white = multiply(inverse(a), neutral);
    double y = white[1];
    for (double& v : white) v /= y;
    raw2xyz = inverse(a);
    for (auto& row : raw2xyz)
      for (double& v : row) v /= y;  // the brightest neutral lands on Y = 1
    toXyz = multiply(adaptation(white, kD50), raw2xyz);
    if (forwards) {
      // The file's own way from balanced camera values to D50. It is fitted to real surfaces, so it goes first when
      // present, as the DNG specification asks. The white found above still says what the light was.
      const Mat f = two ? mixed(kelvin, forward[0], forward[1]) : forward[0], back = inverse(two ? mixed(kelvin, unit[0], unit[1]) : unit[0]);
      const Vec reference = multiply(back, neutral);
      Mat balance{};
      for (int c = 0; c < 3; ++c) balance[c][c] = 1 / reference[c];
      toXyz = multiply(f, multiply(balance, back));
      raw2xyz = multiply(adaptation(kD50, white), toXyz);
    }
  }
  if (!colour) blockers.push_back("No camera colour matrix. Choose an approximate transform explicitly.");
  m["balance"] = {{"asShotGains", gain}, {"present", asShot}, {"estimatedKelvin", std::round(kelvin)}};
  m["colour"] = {{"source", dng ? "matrices in the DNG" : "decoder's camera table"}, {"dngMatrices", matrices}, {"present", colour}, {"forward", forwards}};

  // --- corrections still owed, each with one owner
  json opcodes = json::array();
  std::vector<GainMap> gains;
  int pending = 0;
  for (int k = 0; k < 3 && dng; ++k) {
    const auto& op = col.dng_levels.rawopcodes[k];
    if (!op.data || !op.len) continue;
    json list;
    try {
      list = parseOpcodes(static_cast<const uint8_t*>(op.data), op.len);
    } catch (const std::exception&) {
      blockers.push_back("DNG correction list " + std::to_string(k + 1) + " is malformed.");
      continue;
    }
    for (auto& o : list) {
      o["list"] = k + 1;
      size_t offset = o["offset"];
      o.erase("offset");
      if (k == 1 && o["name"] == "GainMap" && (bayer || linear)) {
        try {
          gains.push_back(readGainMap(static_cast<const uint8_t*>(op.data) + offset, o["bytes"]));
          o["status"] = "applied by engine";
          opcodes.push_back(o);
          continue;
        } catch (const std::exception& e) {
          warnings.push_back(e.what());
        }
      }
      o["status"] = "pending";
      ++pending;
      std::string what = "DNG correction " + o["name"].get<std::string>() + " is not applied yet.";
      (o["optional"].get<bool>() ? warnings : blockers).push_back(what);
      opcodes.push_back(o);
    }
  }
  m["opcodes"] = opcodes;
  m["corrections"] = {{"linearisation", "decoder"}, {"blackSubtraction", "engine"}, {"whiteBalance", "engine"},
                      {"demosaic", bayer ? "engine" : "not needed"}, {"dngOpcodes", opcodes.empty() ? "none present" : pending ? "pending" : "engine"},
                      {"orientation", "engine"}, {"autoBrightness", "disabled"}};
  if (dng) warnings.push_back("Earlier in-camera processing (burst merging, denoising) cannot be ruled out.");

  // --- clipping, counted on stored values
  const int W = sz.width, H = sz.height, flip = sz.flip;
  if (!W || !H) throw Failure("The RAW file has no image area.");
  std::array<uint64_t, 3> clipped{}, total{};
  auto site = [&](int r, int c, int ch) -> double {
    size_t y = r + sz.top_margin, x = c + sz.left_margin;
    if (mosaic) return rd.raw_image[y * (sz.raw_pitch / 2) + x];
    if (rd.color3_image) return rd.color3_image[y * (sz.raw_pitch / 6) + x][ch];
    return rd.color4_image[y * (sz.raw_pitch / 8) + x][ch];
  };
  const bool viewable = (bayer || linear) && id.colors == 3;
  const bool keep = scene && viewable && blockers.empty();
  std::vector<float> flat;         // normalised mosaic, or interleaved RGB for linear files
  std::vector<uint8_t> flatClip;
  if (keep) flat.resize(size_t(W) * H * (bayer ? 1 : 3)), flatClip.resize(size_t(W) * H);
  if (viewable) {
    // Whole CFA cells averaged down to at most 1024 px, one pass, no interpolation.
    const int cell = 2, factor = cell * std::max(1, int(std::ceil(std::max(W, H) / (1024.0 * cell))));
    const int pw = std::max(1, W / factor), ph = std::max(1, H / factor);
    std::vector<std::array<float, 3>> sum(size_t(pw) * ph), count(size_t(pw) * ph);
    for (int r = 0; r < H; ++r)
      for (int c = 0; c < W; ++c) {
        const int px = c / factor, py = r / factor;
        const bool inside = px < pw && py < ph;
        for (int k = 0; k < (bayer ? 1 : 3); ++k) {
          const int raw = bayer ? lr->COLOR(r, c) : k, ch = raw == 3 ? 1 : raw;
          const double v = site(r, c, ch), b = black(r, c, raw);
          ++total[ch];
          if (v >= white[ch]) ++clipped[ch];
          double g = 1;
          for (auto& map : gains)
            if (map.covers(r, c, ch, bayer)) g *= map.at((r + 0.5) / H, (c + 0.5) / W, ch);
          const float value = float((v - b) / (white[ch] - b) * g);
          if (keep) {
            const size_t at = size_t(r) * W + c;
            flat[bayer ? at : 3 * at + k] = value;
            if (v >= white[ch]) flatClip[at] |= bayer ? 1 : 1 << k;
          }
          if (inside) {
            auto i = size_t(py) * pw + px;
            sum[i][ch] += value;
            count[i][ch] += 1;
          }
        }
      }
    const bool turn = sz.flip & 4;
    out.previewWidth = turn ? ph : pw;
    out.previewHeight = turn ? pw : ph;
    out.preview.resize(size_t(pw) * ph * 4);
    const double exposure = std::exp2(m["levels"]["baselineExposureEV"].get<double>());
    for (int y = 0; y < out.previewHeight; ++y)
      for (int x = 0; x < out.previewWidth; ++x) {
        int r = turn ? x : y, c = turn ? y : x;
        if (sz.flip & 2) r = ph - 1 - r;
        if (sz.flip & 1) c = pw - 1 - c;
        size_t i = size_t(r) * pw + c, o = (size_t(y) * out.previewWidth + x) * 4;
        std::array<double, 3> cam;
        for (int k = 0; k < 3; ++k) cam[k] = count[i][k] ? sum[i][k] / count[i][k] * exposure : 0;
        // Preview only: stop every channel at the same white, so clipped light is not tinted.
        for (int k = 0; k < 3; ++k) cam[k] = std::min(cam[k], neutral[k]);
        static const Mat srgb{{{3.1338561, -1.6168667, -0.4906146}, {-0.9787684, 1.9161415, 0.0334540}, {0.0719453, -0.2289914, 1.4052427}}};
        Vec rgb = colour ? multiply(srgb, multiply(toXyz, cam)) : Vec{cam[0] * gain[0], cam[1], cam[2] * gain[2]};
        for (int k = 0; k < 3; ++k) out.preview[o + k] = uint8_t(std::lround(encode(rgb[k]) * 255));
        out.preview[o + 3] = 255;
      }
  }
  if (keep) {
    lr->recycle();  // the decoder's copy is no longer needed
    Scene& s = *scene;
    s = {};
    std::vector<float> rgb;
    std::vector<uint8_t> clip;
    if (bayer) {
      std::array<Site, 4> pattern;
      for (int i = 0; i < 4; ++i) pattern[i] = cfa[i] == 'R' ? Site::R : cfa[i] == 'B' ? Site::B : Site::G;
      demosaic(flat, flatClip, pattern, neutral, W, H, rgb, clip);
      std::vector<float>().swap(flat);
    } else {
      rgb.swap(flat), clip.swap(flatClip);
    }
    const bool turn = flip & 4;
    s.width = turn ? H : W, s.height = turn ? W : H;
    s.noise = noise;
    if (s.noise.known && !gains.empty()) {
      auto& shade = s.noise.shading;
      shade.width = 33, shade.height = 33;
      for (int y = 0; y < 33; ++y)
        for (int x = 0; x < 33; ++x) {
          double r = ((turn ? x : y) + 0.5) / 33, c = ((turn ? y : x) + 0.5) / 33, sum = 0;
          if (flip & 2) r = 1 - r;
          if (flip & 1) c = 1 - c;
          const int row = int(r * H) & ~1, column = int(c * W) & ~1;
          for (int q = 0; q < 4; ++q) {  // the four sites of one cell, each with its own map
            double g = 1;
            for (auto& map : gains)
              if (map.covers(row + q / 2, column + q % 2, 1, bayer)) g *= map.at(r, c, 1);
            sum += g / 4;
          }
          shade.stops.push_back(float(std::log2(std::max(sum, 1e-3))));
        }
    }
    s.neutral = neutral, s.toXyz = raw2xyz, s.baselineEV = m["levels"]["baselineExposureEV"];
    if (!flip) {
      s.rgb.swap(rgb), s.clip.swap(clip);
    } else {
      s.rgb.resize(rgb.size()), s.clip.resize(clip.size());
      for (int y = 0; y < s.height; ++y)
        for (int x = 0; x < s.width; ++x) {
          int r = turn ? x : y, c = turn ? y : x;
          if (flip & 2) r = H - 1 - r;
          if (flip & 1) c = W - 1 - c;
          size_t from = size_t(r) * W + c, to = size_t(y) * s.width + x;
          for (int k = 0; k < 3; ++k) s.rgb[3 * to + k] = rgb[3 * from + k];
          s.clip[to] = clip[from];
        }
    }
  }
  json frac = json::array();
  for (int c = 0; c < 3; ++c) frac.push_back(total[c] ? double(clipped[c]) / total[c] : 0.0);
  m["clipping"] = {{"fraction", frac}, {"count", clipped}};
  if (clipped[0] + clipped[1] + clipped[2]) warnings.push_back("Some highlights are clipped. Their true brightness is unknown.");
  m["warnings"] = warnings;
  m["blockers"] = blockers;
  m["renderable"] = blockers.empty();
  m["ok"] = true;
}
}  // namespace

json parseOpcodes(const uint8_t* d, size_t n) {  // always big-endian
  static const char* kNames[] = {"", "WarpRectilinear", "WarpFisheye", "FixVignetteRadial", "FixBadPixelsConstant",
                                 "FixBadPixelsList", "TrimBounds", "MapTable", "MapPolynomial", "GainMap",
                                 "DeltaPerRow", "DeltaPerColumn", "ScalePerRow", "ScalePerColumn", "WarpRectilinear2"};
  size_t at = 0;
  auto u32 = [&] {
    if (n - at < 4) throw std::runtime_error("opcode list is truncated");
    uint32_t v = uint32_t(d[at]) << 24 | uint32_t(d[at + 1]) << 16 | uint32_t(d[at + 2]) << 8 | d[at + 3];
    at += 4;
    return v;
  };
  json list = json::array();
  const uint32_t count = u32();
  for (uint32_t i = 0; i < count; ++i) {
    uint32_t id = u32();
    u32();  // minimum DNG version
    uint32_t flags = u32(), bytes = u32();
    if (n - at < bytes) throw std::runtime_error("opcode list is truncated");
    const size_t offset = at;
    at += bytes;
    list.push_back({{"offset", offset}, {"id", id}, {"name", id >= 1 && id <= 14 ? kNames[id] : "Unknown " + std::to_string(id)},
                    {"optional", bool(flags & 1)}, {"bytes", bytes}});
  }
  return list;
}

Decoded decodeRaw(const uint8_t* data, size_t size, Scene* scene) {
  Decoded out;
  try {
    if (!data || !size) throw Failure("The file is empty.");
    decode(data, size, out, scene);
  } catch (const std::exception& e) {
    out = {};
    out.manifest = {{"ok", false}, {"error", e.what()}};
  } catch (...) {
    out = {};
    out.manifest = {{"ok", false}, {"error", "The decoder failed unexpectedly."}};
  }
  return out;
}
}  // namespace darkroom
