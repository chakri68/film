#pragma once
#include <filesystem>
#include <fstream>

#include "profiles.hpp"
namespace darkroom {
inline Files readProfileDir(const std::filesystem::path& dir) {
  Files f;
  for (auto& e : std::filesystem::directory_iterator(dir))
    if (e.path().extension() == ".json") {
      std::ifstream in(e.path());
      f[e.path().filename().string()] = Json::parse(in);
    }
  return f;
}
}  // namespace darkroom
