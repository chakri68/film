// darkroom validate|calibrate|wedge|frame PROFILE_DIR [...]   |   darkroom decode FILE [PREVIEW.ppm]
#include <cstdio>
#include <iostream>

#include "decoder.hpp"
#include "engine.hpp"
#include "files.hpp"
#include <sys/resource.h>
using namespace darkroom;

static Engine load(const char* dir) {
  Files f = readProfileDir(dir);
  return Engine(loadProfiles(f, true), calibrationFromJson(f.at("print-calibration.json")));
}
static double peakMiB() {
  rusage u{};
  getrusage(RUSAGE_SELF, &u);
  return u.ru_maxrss / 1024.0;
}
int main(int argc, char** argv) try {
  const std::string cmd = argc > 2 ? argv[1] : "";
  if (cmd == "validate") {
    auto problems = validateProfiles(readProfileDir(argv[2]), true);
    for (auto& p : problems) std::cout << p << "\n";
    std::cout << (problems.empty() ? "Profiles are valid.\n" : "");
    return !problems.empty();
  }
  if (cmd == "calibrate") {
    Calibration c = Engine::calibrate(loadProfiles(readProfileDir(argv[2])));
    std::ofstream(std::filesystem::path(argv[2]) / "print-calibration.json") << calibrationToJson(c).dump(1) << "\n";
    std::cout << calibrationToJson(c).dump(1) << "\n";
    return 0;
  }
  if (cmd == "wedge") {
    std::cout << wedge(load(argv[2]), argc > 3 ? argv[3] : "normal").dump() << "\n";
    return 0;
  }
  if (cmd == "frame") {
    FrameStats s = renderSyntheticFrame(load(argv[2]), 4080, 3072);
    std::printf("{\"seconds\":%.2f,\"bufferMiB\":%.0f,\"checksum\":%.0f,\"peakMiB\":%.0f}\n", s.seconds,
                s.bufferBytes / 1048576.0, s.checksum, peakMiB());
    return 0;
  }
  if (cmd == "decode") {
    std::ifstream in(argv[2], std::ios::binary);
    std::vector<uint8_t> b{std::istreambuf_iterator<char>(in), {}};
    Decoded d = decodeRaw(b.data(), b.size());
    std::cout << d.manifest.dump(1) << "\n";
    std::cerr << "peak MiB " << peakMiB() << "\n";
    if (argc > 3 && !d.preview.empty()) {
      std::ofstream o(argv[3], std::ios::binary);
      o << "P6\n" << d.previewWidth << " " << d.previewHeight << "\n255\n";
      for (size_t i = 0; i < d.preview.size(); i += 4) o.write(reinterpret_cast<char*>(&d.preview[i]), 3);
    }
    return d.manifest["ok"] != true;
  }
  std::cerr << "usage: darkroom validate|calibrate|wedge|frame PROFILE_DIR | decode FILE [PREVIEW.ppm]\n";
  return 2;
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
