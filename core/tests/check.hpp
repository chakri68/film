#pragma once
#include <cstdio>
#include <fstream>
#include <iterator>
#include <string>
#include <vector>
inline int failures = 0, checks = 0;
#define CHECK(cond, ...)                                        \
  do {                                                          \
    ++checks;                                                   \
    if (!(cond)) {                                              \
      ++failures;                                               \
      std::printf("FAIL %s:%d %s  ", __FILE__, __LINE__, #cond); \
      std::printf(" " __VA_ARGS__);                              \
      std::puts("");                                            \
    }                                                           \
  } while (0)
inline int report() {
  std::printf("%d checks, %d failures\n", checks, failures);
  return failures != 0;
}
inline std::vector<unsigned char> slurp(const std::string& p) {
  std::ifstream f(p, std::ios::binary);
  return {std::istreambuf_iterator<char>(f), {}};
}
