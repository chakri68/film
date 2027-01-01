// Usage: test_decoder FIXTURE_DIR
#include <algorithm>
#include <cmath>
#include <cstring>
#include <filesystem>

#include "check.hpp"
#include "decoder.hpp"
using namespace darkroom;
namespace fs = std::filesystem;

// Set the TIFF orientation tag in the first directory. Returns false if absent.
static bool setOrientation(std::vector<unsigned char>& b, int value) {
  const bool le = b[0] == 'I';
  auto u16 = [&](size_t p) { return le ? b[p] | b[p + 1] << 8 : b[p] << 8 | b[p + 1]; };
  size_t ifd = le ? b[4] | b[5] << 8 | b[6] << 16 | size_t(b[7]) << 24 : size_t(b[4]) << 24 | b[5] << 16 | b[6] << 8 | b[7];
  for (int i = 0, n = u16(ifd); i < n; ++i) {
    size_t e = ifd + 2 + 12 * i;
    if (u16(e) != 274) continue;
    b[e + 8] = le ? value : 0;
    b[e + 9] = le ? 0 : value;
    return true;
  }
  return false;
}

// Overwrite every gain in the file's four gain maps: `left` for the left half, `right` for the right.
static int setGains(std::vector<unsigned char>& b, float left, float right) {
  const unsigned char start[] = {0, 0, 0, 4, 0, 0, 0, 9, 1, 3, 0, 0};
  auto it = std::search(b.begin(), b.end(), std::begin(start), std::end(start));
  if (it == b.end()) return 0;
  size_t at = it - b.begin() + 4;
  auto u32 = [&](size_t p) { return uint32_t(b[p]) << 24 | b[p + 1] << 16 | b[p + 2] << 8 | b[p + 3]; };
  int maps = 0;
  for (; maps < 4; ++maps) {
    const size_t body = at + 16, rows = u32(body + 32), cols = u32(body + 36), values = body + 76;
    for (size_t r = 0; r < rows; ++r)
      for (size_t c = 0; c < cols; ++c) {
        uint32_t v;
        float g = c < cols / 2 ? left : right;
        std::memcpy(&v, &g, 4);
        for (int k = 0; k < 4; ++k) b[values + 4 * (r * cols + c) + k] = v >> (24 - 8 * k);
      }
    at = body + u32(at + 12);
  }
  return maps;
}
// Mean linear light of mid-tone preview pixels in b divided by the same pixels in a, within columns [x0, x1).
static double ratio(const Decoded& a, const Decoded& b, double x0, double x1) {
  auto linear = [](int v) { double e = v / 255.0; return e <= 0.04045 ? e / 12.92 : std::pow((e + 0.055) / 1.055, 2.4); };
  double sa = 0, sb = 0;
  for (int y = 0; y < a.previewHeight; ++y)
    for (int x = int(x0 * a.previewWidth); x < int(x1 * a.previewWidth); ++x) {
      const uint8_t *p = &a.preview[(size_t(y) * a.previewWidth + x) * 4], *q = &b.preview[(size_t(y) * a.previewWidth + x) * 4];
      if (std::min({p[0], p[1], p[2]}) < 60 || std::max({q[0], q[1], q[2]}) > 230) continue;
      for (int k = 0; k < 3; ++k) sa += linear(p[k]), sb += linear(q[k]);
    }
  return sa > 0 ? sb / sa : 0;
}

int main(int argc, char** argv) {
  // opcode parsing
  const unsigned char gain[] = {0, 0, 0, 1, 0, 0, 0, 9, 1, 3, 0, 0, 0, 0, 0, 0, 0, 0, 0, 4, 1, 2, 3, 4};
  auto ops = parseOpcodes(gain, sizeof gain);
  CHECK(ops.size() == 1 && ops[0]["name"] == "GainMap" && ops[0]["optional"] == false);
  bool threw = false;
  try { parseOpcodes(gain, sizeof gain - 1); } catch (const std::exception&) { threw = true; }
  CHECK(threw);

  // input that is not RAW
  CHECK(decodeRaw(nullptr, 0).manifest["ok"] == false);
  std::string words(5000, 'x');
  CHECK(decodeRaw(reinterpret_cast<const uint8_t*>(words.data()), words.size()).manifest["ok"] == false);
  std::vector<uint8_t> jpeg(5000, 0);
  std::memcpy(jpeg.data(), "\xff\xd8\xff\xe0\0\x10JFIF\0", 11);
  CHECK(decodeRaw(jpeg.data(), jpeg.size()).manifest["ok"] == false);

  int seen = 0;
  for (auto& entry : fs::directory_iterator(argc > 1 ? argv[1] : "fixtures/raw")) {
    if (!entry.is_regular_file()) continue;
    ++seen;
    const std::string name = entry.path().filename().string();
    auto bytes = slurp(entry.path().string());
    const auto copy = bytes;
    Decoded d = decodeRaw(bytes.data(), bytes.size());
    CHECK(d.manifest["ok"] == true, "%s: %s", name.c_str(), d.manifest.value("error", "").c_str());
    if (d.manifest["ok"] != true) continue;
    CHECK(bytes == copy, "source bytes changed");
    CHECK(d.manifest["noise"]["known"] == (name.find(".dng") != std::string::npos), "%s", name.c_str());
    CHECK(d.manifest["layout"]["kind"] == "bayer", "%s", name.c_str());
    CHECK(d.manifest["renderable"] == true, "%s %s", name.c_str(), d.manifest["blockers"].dump().c_str());
    double kelvin = d.manifest["balance"]["estimatedKelvin"];
    CHECK(kelvin > 1500 && kelvin < 12000, "%s %g K", name.c_str(), kelvin);
    if (name.find("220618") != std::string::npos) {  // values read straight from the file's tags
      CHECK(std::abs(d.manifest["levels"]["black"][1].get<double>() - 1019.8477) < 1e-3, "%s", d.manifest["levels"].dump().c_str());
      CHECK(std::abs(d.manifest["colour"]["dngMatrices"][0]["xyzToCamera"][0][1].get<double>() + 0.2068) < 1e-6);
      CHECK(d.manifest["opcodes"].size() == 4 && d.manifest["corrections"]["dngOpcodes"] == "engine");
      CHECK(kelvin < 3200, "campfire should be warm, got %g", kelvin);
    }
    CHECK(d.preview.size() == size_t(d.previewWidth) * d.previewHeight * 4);
    for (auto& b : d.manifest["levels"]["black"]) CHECK(b.get<double>() < d.manifest["levels"]["white"][0].get<double>());
    CHECK(d.manifest["opcodes"].empty() == (d.manifest["corrections"]["dngOpcodes"] == "none present"));
    Decoded again = decodeRaw(bytes.data(), bytes.size());
    CHECK(again.manifest == d.manifest && again.preview == d.preview, "%s not repeatable", name.c_str());

    if (name.find("203435") != std::string::npos) {
      auto flat = bytes, half = bytes;
      CHECK(setGains(flat, 1, 1) == 4 && setGains(half, 1, 2) == 4);
      Decoded f = decodeRaw(flat.data(), flat.size()), h = decodeRaw(half.data(), half.size());
      double l = ratio(f, h, 0, 0.45), r = ratio(f, h, 0.55, 1);
      CHECK(std::abs(l - 1) < 1e-6, "left %g", l);
      CHECK(std::abs(r - 2) < 0.02, "right %g", r);
    }

    if (name.find("pixel8pro") != std::string::npos) {  // its white balance is given as the colour of the light
      CHECK(d.manifest["balance"]["present"] == true && std::abs(kelvin - 5973) < 50, "%g K", kelvin);
      CHECK(d.manifest["colour"]["forward"] == true);
      double mean[3]{};  // a grey cloth
      for (int y = d.previewHeight / 10; y < d.previewHeight * 3 / 10; ++y)
        for (int x = d.previewWidth / 2; x < d.previewWidth * 9 / 10; ++x)
          for (int c = 0; c < 3; ++c) mean[c] += d.preview[(size_t(y) * d.previewWidth + x) * 4 + c];
      CHECK(std::abs(mean[0] / mean[1] - 1) < 0.06 && std::abs(mean[2] / mean[1] - 1) < 0.06, "cloth %g %g", mean[0] / mean[1], mean[2] / mean[1]);
      // Without a usable value the photo still opens, with a warning.
      auto spoiled = bytes;
      const unsigned char tag[] = {0x29, 0xc6, 5, 0, 2, 0, 0, 0};
      auto it = std::search(spoiled.begin(), spoiled.end(), std::begin(tag), std::end(tag));
      CHECK(it != spoiled.end());
      if (it != spoiled.end()) {
        std::fill(it + 8, it + 12, 0xff);  // points past the end of the file
        Decoded s = decodeRaw(spoiled.data(), spoiled.size());
        CHECK(s.manifest["ok"] == true && s.manifest["balance"]["present"] == false && s.manifest["warnings"].dump().find("No as-shot") != std::string::npos);
      }
    }

    // truncated at half and near the end
    for (double part : {0.5, 0.97}) {
      Decoded t = decodeRaw(bytes.data(), size_t(bytes.size() * part));
      CHECK(t.manifest["ok"] == false, "%s truncated to %.0f%% was accepted", name.c_str(), part * 100);
      CHECK(t.preview.empty());
    }
    // turned a quarter: dimensions swap once and pixels move, not change
    auto turned = bytes;
    auto upright = bytes;
    if (setOrientation(turned, 6) && setOrientation(upright, 1)) {
      Decoded t = decodeRaw(turned.data(), turned.size()), u = decodeRaw(upright.data(), upright.size());
      CHECK(t.previewWidth == u.previewHeight && t.previewHeight == u.previewWidth, "%s", name.c_str());
      CHECK(t.manifest["sizes"]["oriented"][0] == u.manifest["sizes"]["oriented"][1]);
      // Orientation 6: the stored bottom-left corner is shown top-left.
      size_t from = size_t(u.previewHeight - 1) * u.previewWidth * 4;
      CHECK(std::equal(&t.preview[0], &t.preview[4], &u.preview[from]), "%s", name.c_str());
    }
  }
  CHECK(seen > 0, "no RAW fixtures; run tools/fetch_fixtures.sh");
  return report();
}
