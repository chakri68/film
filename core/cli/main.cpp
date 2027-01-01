// darkroom validate|calibrate|wedge PROFILE_DIR [...]   |   darkroom decode FILE [PREVIEW.ppm]
#include <atomic>
#include <chrono>
#include <cstdio>
#include <iostream>
#include <thread>

#include "darkroom.hpp"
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
static void openInto(Darkroom& d, const char* path) {
  std::ifstream in(path, std::ios::binary);
  std::vector<uint8_t> b{std::istreambuf_iterator<char>(in), {}};
  if (b.size() > 2 && b[0] == 'P' && b[1] == '6') {  // finished picture, already decoded
    int w = 0, h = 0, used = 0;
    if (std::sscanf(reinterpret_cast<char*>(b.data()), "P6 %d %d 255%n", &w, &h, &used) != 2 || b.size() < size_t(used) + 1 + size_t(w) * h * 3)
      throw std::runtime_error("The PPM file is not valid.");
    std::vector<uint8_t> rgba(size_t(w) * h * 4, 255);
    for (size_t i = 0; i < size_t(w) * h; ++i)
      for (int c = 0; c < 3; ++c) rgba[4 * i + c] = b[used + 1 + 3 * i + c];
    d.openPicture(rgba.data(), w, h);
  } else if (Json m = d.open(b.data(), b.size()); m["ok"] != true) throw std::runtime_error(m["error"].get<std::string>());
}
static void writePicture(const char* path, const std::vector<uint8_t>& rgba, int width, int height) {
  std::vector<uint8_t> rgb;
  rgb.reserve(rgba.size() / 4 * 3);
  for (size_t i = 0; i < rgba.size(); i += 4) rgb.insert(rgb.end(), &rgba[i], &rgba[i] + 3);
  std::ofstream o(path, std::ios::binary);
  o << "P6\n" << width << " " << height << "\n255\n";
  o.write(reinterpret_cast<const char*>(rgb.data()), std::streamsize(rgb.size()));
  if (!o) throw std::runtime_error(std::string("Could not write ") + path);
}
int main(int argc, char** argv) try {
  const std::string cmd = argc > 2 ? argv[1] : "";
  if (cmd == "validate") {
    std::vector<std::string> problems;
    for (auto& stock : {kNight, kDay})
      for (auto& p : validateProfiles(readProfileDir(argv[2]), true, stock)) problems.push_back(p);
    for (auto& p : problems) std::cout << p << "\n";
    std::cout << (problems.empty() ? "Profiles are valid.\n" : "");
    return !problems.empty();
  }
  if (cmd == "calibrate") {
    for (auto& stock : {kNight, kDay}) {
      const Json c = calibrationToJson(Engine::calibrate(loadProfiles(readProfileDir(argv[2]), false, stock)), stock);
      std::ofstream(std::filesystem::path(argv[2]) / calibrationFile(stock)) << c.dump(1) << "\n";
      std::cout << c.dump(1) << "\n";
    }
    return 0;
  }
  if (cmd == "wedge") {
    std::cout << wedge(load(argv[2]), argc > 3 ? argv[3] : "normal").dump() << "\n";
    return 0;
  }
  if ((cmd == "print" || cmd == "negative") && argc > 6) {
    Darkroom d(readProfileDir(argv[2]));
    openInto(d, argv[3]);
    std::ifstream rin(argv[4]);
    const bool table = cmd == "negative";  // as it looks on a light table
    Json r = table ? d.lightTable(Json::parse(rin), std::stoi(argv[5])) : d.render(Json::parse(rin), std::stoi(argv[5]));
    writePicture(argv[6], table ? d.tablePixels() : d.pixels(), r["width"], r["height"]);
    std::cout << r.dump() << "\n";
    return 0;
  }
  if (cmd == "marks" && argc > 5) {  // where detail is missing, as shares of the frame
    Darkroom d(readProfileDir(argv[2]));
    openInto(d, argv[3]);
    std::ifstream rin(argv[4]);
    const Json recipe = Json::parse(rin);
    d.marks(recipe, std::stoi(argv[5]));
    const auto start = std::chrono::steady_clock::now();
    Json r = d.marks(recipe, std::stoi(argv[5]));
    r["milliseconds"] = 1000 * std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::cout << r.dump() << "\n";
    return 0;
  }
  if (cmd == "reference" && argc > 6) {  // simulated grain; the whole frame unless X Y W H are given, and the print unless "negative" follows
    Darkroom d(readProfileDir(argv[2]));
    openInto(d, argv[3]);
    std::ifstream rin(argv[4]);
    ReferenceOptions options;
    options.samples = std::stoi(argv[5]);
    Region region;
    if (argc > 10) region = {std::stoi(argv[7]), std::stoi(argv[8]), std::stoi(argv[9]), std::stoi(argv[10])};
    options.negative = argc > 11 && std::string(argv[11]) == "negative";
    options.fast = argc > 11 && std::string(argv[11]) == "fast";
    const auto start = std::chrono::steady_clock::now();
    Json r = d.beginReference(Json::parse(rin), 0, region, options);
    std::atomic<int> next{0};
    std::vector<std::thread> threads;
    for (unsigned i = 0; i < std::max(1u, std::thread::hardware_concurrency()); ++i)
      threads.emplace_back([&] { for (int t; (t = next++) < d.referenceTiles();) d.renderReferenceTile(t); });
    for (auto& t : threads) t.join();
    r["seconds"] = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    r["peakMiB"] = peakMiB();
    writePicture(argv[6], d.referencePixels(), r["region"][2], r["region"][3]);
    std::cout << r.dump() << "\n";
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
  std::cerr << "usage: darkroom validate|calibrate|wedge PROFILE_DIR | decode FILE [PREVIEW.ppm] | print PROFILE_DIR FILE RECIPE.json LONG_EDGE OUT.ppm | reference PROFILE_DIR FILE RECIPE.json SAMPLES OUT.ppm [X Y WIDTH HEIGHT]\n";
  return 2;
} catch (const std::exception& e) {
  std::cerr << e.what() << "\n";
  return 1;
}
