#include "grain.hpp"

#include <bit>
#include <algorithm>
#include <cmath>
#include <cstring>
#include <stdexcept>

namespace darkroom {
namespace {
constexpr double kClassFirst = -2.3, kClassStep = 0.3;
constexpr int kClasses = 19;

// Chance of at least n quanta when z are absorbed on average.
double atLeast(int n, double z) {
  double term = std::exp(-z), sum = 0;
  for (int i = 0; i < n; ++i) sum += term, term *= z / (i + 1);
  return std::max(0.0, 1 - sum);
}
double halfPoint(int n) {
  double lo = 0, hi = 100;
  for (int i = 0; i < 80; ++i) (atLeast(n, (lo + hi) / 2) < 0.5 ? lo : hi) = (lo + hi) / 2;
  return lo;
}
double normalQuantile(double p) {
  double lo = -9, hi = 9;
  for (int i = 0; i < 60; ++i) (0.5 * std::erfc(-(lo + hi) / 2 / std::sqrt(2.0)) < p ? lo : hi) = (lo + hi) / 2;
  return lo;
}
struct Random {  // splitmix64
  uint64_t s;
  uint64_t next() {
    uint64_t z = (s += 0x9e3779b97f4a7c15ull);
    z = (z ^ (z >> 30)) * 0xbf58476d1ce4e5b9ull;
    z = (z ^ (z >> 27)) * 0x94d049bb133111ebull;
    return z ^ (z >> 31);
  }
};
uint64_t mix(uint64_t h, uint64_t v) { return Random{h ^ (v * 0xd6e8feb86659fd93ull)}.next(); }
// -ln(u) for u uniform in (0, 1]. Written out so that every platform draws the same grains, and
// without branches because either side of one would be taken at random.
inline float waiting(uint32_t bits) {
  const float u = (float(bits >> 8) + 1) * 0x1p-24f;
  uint32_t i;
  std::memcpy(&i, &u, 4);
  const int e = int(i >> 23) - 127;
  i = (i & 0x7fffff) | 0x3f800000;
  float m;
  std::memcpy(&m, &i, 4);
  const float t = (m - 1) / (m + 1), t2 = t * t;  // t is at most 1/3
  return -(e * 0.69314718f + 2 * t * (1 + t2 * (0.33333333f + t2 * (0.2f + t2 * (0.14285714f + t2 * (0.11111111f + t2 * 0.09090909f))))));
}
typedef float Four __attribute__((vector_size(16)));
// Shares of a cloud in four neighbouring cells, when it is at most 1.5 cells to each side.
inline Four fourShares(float firstEdge, float inverse) {
  const Four step = {0, 1, 2, 3};
  Four t = (firstEdge + step) * inverse;
  t = t > 1 ? Four{1, 1, 1, 1} : t;
  const Four upTo = 0.25f * (2 + t * (3 - t * t));
  return upTo - Four{0, upTo[0], upTo[1], upTo[2]};
}
inline int down(float v) {  // floor, without a library call
  const int i = int(v);
  return i - (float(i) > v);
}
// Share of a cloud (Epanechnikov profile, half-width 1) left of t.
float below(float t) {
  if (t <= -1) return 0;
  if (t >= 1) return 1;
  return 0.25f * (2 + t * (3 - t * t));
}
}  // namespace

GrainModel::GrainModel(const Profiles& p) {
  const double half = halfPoint(p.grain.hits);
  for (int i = 0; i <= kSteps; ++i) table_[i] = float(atLeast(p.grain.hits, half * std::pow(10.0, kLow + i / double(kPerUnit))));
  table_[kSteps + 1] = table_[kSteps];

  double sum = 0, square = 0;
  for (int i = 0; i < 64; ++i) {
    const double f = std::min(std::exp(p.grain.logSigma * normalQuantile((i + 0.5) / 64)), p.grain.maxRadiusRatio);
    radiusFactor[i] = float(f), sum += f * f / 64;
  }
  for (int i = 0; i < 64; ++i) {
    dyeFactor[i] = float(double(radiusFactor[i]) * radiusFactor[i] / sum);
    square += double(dyeFactor[i]) * dyeFactor[i] / 64;
  }
  dyeSquare_ = square;

  std::vector<std::string> order;  // from least to most development
  for (auto& [name, preset] : p.presets) order.push_back(name);
  std::sort(order.begin(), order.end(), [&](auto& a, auto& b) { return p.presets.at(a).developFraction < p.presets.at(b).developFraction; });
  const int normal = int(std::find(order.begin(), order.end(), "normal") - order.begin()), last = int(order.size()) - 1;
  using Amounts = std::array<double, kClasses>;
  std::vector<double> xs;
  for (double x = -3.4; x < 3.65; x += 0.05) xs.push_back(x);
  std::vector<Amounts> basis(xs.size());
  double gram[kClasses][kClasses]{};
  auto between = [&](int c, const std::array<double, 2>& v) {  // from the fastest class to the slowest
    const double t = std::clamp((kClassFirst + c * kClassStep - p.usableLogH[0]) / (p.usableLogH[1] - p.usableLogH[0]), 0.0, 1.0);
    return v[0] * std::pow(v[1] / v[0], t);
  };
  std::array<double, kClasses> starved;
  for (int c = 0; c < kClasses; ++c) starved[c] = between(c, p.grain.starvation);
  for (size_t i = 0; i < xs.size(); ++i)
    for (int c = 0; c < kClasses; ++c) {  // dye of a class as a part of its most
      const double a = activation(float(xs[i] - kClassFirst - c * kClassStep));
      basis[i][c] = a * share(starved[c], a) / share(starved[c], 1);
    }
  for (int a = 0; a < kClasses; ++a)
    for (int b = 0; b < kClasses; ++b)
      for (auto& row : basis) gram[a][b] += row[a] * row[b];
  for (int layer = 0; layer < 3; ++layer) {
    std::vector<Amounts> amount(order.size());
    auto fit = [&](int which, const Amounts* least, const Amounts* most) {  // bounded least squares
      const Curve& curve = p.presets.at(order[which]).curves[layer];
      Amounts b{}, s{};
      for (size_t i = 0; i < xs.size(); ++i)
        for (int c = 0; c < kClasses; ++c) b[c] += basis[i][c] * curve(xs[i]);
      for (int sweep = 0; sweep < 4000; ++sweep)
        for (int c = 0; c < kClasses; ++c) {
          double r = b[c];
          for (int k = 0; k < kClasses; ++k) r -= gram[c][k] * s[k];
          s[c] = std::clamp(s[c] + r / gram[c][c], least ? (*least)[c] : 0.0, most ? (*most)[c] : 1e9);
        }
      amount[which] = s;
      for (size_t i = 0; i < xs.size(); ++i) {
        double got = 0;
        for (int c = 0; c < kClasses; ++c) got += s[c] * basis[i][c];
        worst_ = std::max(worst_, std::abs(got - curve(xs[i])));
      }
    };
    fit(normal, nullptr, nullptr);
    for (int i = normal + 1; i <= last; ++i) fit(i, &amount[i - 1], nullptr);
    for (int i = normal - 1; i >= 0; --i) fit(i, nullptr, &amount[i + 1]);
    for (int c = 0; c < kClasses; ++c) {
      const double present = amount[last][c] / p.presets.at(order[last]).developFraction;
      if (present < 1e-9) continue;
      GrainClass g;
      g.logH = kClassFirst + c * kClassStep;
      g.dye = between(c, p.grain.dyePerGrain[layer]);
      g.radius = between(c, p.grain.radiusUm[layer]);
      g.starved = starved[c];
      g.perUm2 = present / (g.dye * share(g.starved, 1));
      const double part = std::min(1.0, kMostGrains / (g.perUm2 * kGrainCellUm * kGrainCellUm));
      g.drawn = std::sqrt(part), g.perUm2 *= part, g.dye /= g.drawn;
      for (size_t i = 0; i < order.size(); ++i) {
        g.develops[order[i]] = float(amount[i][c] / present);
        maxRadius_ = std::max(maxRadius_, g.radius * p.presets.at(order[i]).cloudScale * radiusFactor[63]);
      }
      layers[layer].push_back(g);
    }
  }
}
double GrainModel::mean(int layer, double logH, const std::string& process) const {
  double s = 0;
  for (auto& g : layers[layer]) {
    const double a = activation(float(logH - g.logH));
    s += g.perUm2 * g.dye / g.drawn * g.develops.at(process) * a * share(g.starved, a);
  }
  return s;
}
double GrainModel::smooth(int layer, double logH, const std::string& process) const {
  double s = 0;
  for (auto& g : layers[layer]) {
    const double a = activation(float(logH - g.logH));
    s += g.perUm2 * g.dye * (1 / g.drawn - 1) * g.develops.at(process) * a * share(g.starved, a);
  }
  return s;
}
double GrainModel::variance(int layer, double logH, const std::string& process) const {
  double s = 0;
  for (auto& g : layers[layer]) {
    const double a = activation(float(logH - g.logH)), each = g.dye * share(g.starved, a);
    s += g.perUm2 * each * each * dyeSquare_ * g.develops.at(process) * a;
  }
  return s;
}

double GrainModel::cloudSigma(int layer, const std::string& process) const {
  double s = 0, total = 0;
  for (auto& g : layers[layer]) {
    const double each = g.dye * share(g.starved, 1), weight = g.perUm2 * each * each * g.develops.at(process);
    s += weight * g.radius * g.radius / 3, total += weight;
  }
  return total > 0 ? std::sqrt(s / total) : 0;
}
float noiseAt(uint32_t seed, int layer, int x, int y) {
  Random random{mix(mix(seed, 0x66617374 + uint64_t(layer)), uint64_t(uint32_t(y)) << 32 | uint32_t(x))};
  const int heads = std::popcount(random.next());  // as in coarseGrain()
  return (float(heads - 32) + float(random.next() >> 40) * 0x1p-24f - 0.5f) * float(1 / std::sqrt(16 + 1.0 / 12));
}
std::vector<float> coarseGrain(uint32_t seed, int width, int height, double pitch, const std::array<double, 3>& sigmaUm) {
  std::vector<float> out(size_t(width) * height * 3);
  Random random{mix(seed, 0x70726576)};
  const float scale = float(1 / std::sqrt(16 + 1.0 / 12));
  for (float& v : out) {  // 64 coin flips, smoothed by one step: close to a bell curve and the same everywhere
    const int heads = std::popcount(random.next());
    v = (float(heads - 32) + float(random.next() >> 40) * 0x1p-24f - 0.5f) * scale;
  }
  // The share of a pixel's dye that blur carries over each side, for blur much smaller than the pixel.
  std::array<float, 3> side;
  for (int c = 0; c < 3; ++c) side[c] = float(std::min(0.25, 0.2821 * sigmaUm[c] / pitch));
  const size_t row = size_t(width) * 3;
  auto soften = [&](size_t count, size_t from, size_t step) {
    float before[3], here[3];
    for (int c = 0; c < 3; ++c) before[c] = here[c] = out[from + c];
    for (size_t i = 0; i < count; ++i) {
      float* p = &out[from + i * step];
      const float* q = i + 1 < count ? p + step : p;
      for (int c = 0; c < 3; ++c) {
        here[c] = p[c];
        const float after = q[c];
        p[c] = here[c] + side[c] * (before[c] + after - 2 * here[c]);
        before[c] = here[c];
      }
    }
  };
  for (int y = 0; y < height; ++y) soften(width, y * row, 3);
  std::vector<float> above(out.begin(), out.begin() + row);
  for (int y = 0; y < height; ++y) {
    float* p = &out[y * row];
    const float* below = y + 1 < height ? p + row : p;
    for (size_t i = 0; i < row; ++i) {
      const float now = p[i];
      p[i] = now + side[i % 3] * (above[i] + below[i] - 2 * now);
      above[i] = now;
    }
  }
  return out;
}

// Positions are taken from the corner of the frame, never of a tile, so that rounding cannot make
// one tile accept a grain that its neighbour rejects.
float LightPlane::at(float x, float y) const {
  const float scale = float(1 / pitch);
  const float fx = std::clamp(x * scale - 0.5f, float(left), float(left + width - 1)), fy = std::clamp(y * scale - 0.5f, float(top), float(top + height - 1));
  const int ix = int(fx), iy = int(fy);
  const int i = std::min(ix - left, width - 1), j = std::min(iy - top, height - 1);
  const int right = i + 1 < width, down = j + 1 < height ? width : 0;
  const float a = fx - ix, b = fy - iy, *p = &logH[size_t(j) * width + i];
  const float high = p[0] + a * (p[right] - p[0]), low = p[down] + a * (p[down + right] - p[down]);
  return high + b * (low - high);
}
std::array<float, 2> LightPlane::range(double x0, double y0, double x1, double y1) const {
  // One sample wider than needed, so rounding inside at() cannot step outside.
  auto index = [&](double v, int first, int n, int extra) { return std::clamp(int(std::floor(v / pitch - 0.5)) + extra - first, 0, n - 1); };
  const int i0 = index(x0, left, width, -1), i1 = index(x1, left, width, 2), j0 = index(y0, top, height, -1), j1 = index(y1, top, height, 2);
  float least = 1e9f, most = -1e9f;
  for (int j = j0; j <= j1; ++j)
    for (int i = i0; i <= i1; ++i) {
      const float v = logH[size_t(j) * width + i];
      least = std::min(least, v), most = std::max(most, v);
    }
  return {least, most};
}

void depositGrains(const GrainModel& m, const std::string& process, double cloudScale, int layer, uint32_t seed,
                   const LightPlane& light, DyePlane& out, std::vector<Grain>* seen) {
  const double reach = m.maxRadius(), right = out.x0 + out.width * out.cell, bottom = out.y0 + out.height * out.cell;
  auto cellOf = [](double v) { return int(std::floor(v / kGrainCellUm)); };
  struct Kind {
    float logH, meanWait, develops, dye, radius;
    uint64_t salt;
    std::array<float, 66> share;  // by activation, in 64 steps
  };
  std::vector<Kind> kinds;
  for (auto& g : m.layers[layer])
    if (g.develops.at(process) > 0)
      kinds.push_back({float(g.logH), float(1 / (g.perUm2 * kGrainCellUm * kGrainCellUm)), g.develops.at(process),
                       float(g.dye / (out.cell * out.cell)), float(g.radius * cloudScale), uint64_t(std::lround(g.logH * 1000) + 100000), {}});
  for (size_t i = 0, k = 0; i < m.layers[layer].size(); ++i) {
    const GrainClass& g = m.layers[layer][i];
    if (!(g.develops.at(process) > 0)) continue;
    for (int j = 0; j < 66; ++j) kinds[k].share[j] = float(GrainModel::share(g.starved, std::min(j, 64) / 64.0));
    ++k;
  }
  const float invCell = float(1 / out.cell), offsetX = float(out.x0), offsetY = float(out.y0);
  std::array<float, 64> inverseFactor;
  for (int i = 0; i < 64; ++i) inverseFactor[i] = 1 / m.radiusFactor[i];

  // The dye of grains too dense to draw. It follows the light at each cell; the small spread of a cloud does not matter here.
  {
    constexpr float kFrom = -4;
    constexpr int kPer = 64, kCount = 8 * kPer;
    std::array<float, kCount + 2> table;
    for (int i = 0; i < kCount + 2; ++i) table[i] = float(m.smooth(layer, kFrom + double(i) / kPer, process));
    for (int y = 0; y < out.height; ++y)
      for (int x = 0; x < out.width; ++x) {
        const float t = std::clamp((light.at(float(out.x0 + (x + 0.5) * out.cell), float(out.y0 + (y + 0.5) * out.cell)) - kFrom) * kPer, 0.f, float(kCount));
        const int i = int(t);
        out.dye[size_t(y) * out.width + x] += table[i] + (t - i) * (table[i + 1] - table[i]);
      }
  }

  auto deposit = [&](float x, float y, float r, float inverse, float dye) {  // cells
    const int column = down(x - r), line = down(y - r);
    if (r <= 1.5f && column >= 0 && line >= 0 && column + 4 <= out.width && line + 4 <= out.height) {
      const Four across = fourShares(column + 1 - x, inverse) * dye, along = fourShares(line + 1 - y, inverse);
      float* to = &out.dye[size_t(line) * out.width + column];
      for (int j = 0; j < 4; ++j, to += out.width) {
        Four v;
        std::memcpy(&v, to, sizeof v);
        v += across * along[j];
        std::memcpy(to, &v, sizeof v);
      }
      return;
    }
    const int right = down(x + r), bottom = down(y + r);
    if (right < 0 || bottom < 0 || column >= out.width || line >= out.height) return;
    float before = 0;
    for (int j = line; j <= bottom; ++j) {
      const float after = j == bottom ? 1 : below((j + 1 - y) * inverse), row = (after - before) * dye;
      before = after;
      if (j < 0 || j >= out.height) continue;
      float* to = &out.dye[size_t(j) * out.width];
      float left = 0;
      for (int i = column; i <= right; ++i) {
        const float now = i == right ? 1 : below((i + 1 - x) * inverse);
        if (i >= 0 && i < out.width) to[i] += row * (now - left);
        left = now;
      }
    }
  };

  struct Candidate {
    float threshold;
    uint32_t n;
    uint64_t place;
  };
  constexpr int kBatch = 256;
  std::array<Candidate, kBatch> batch;
  for (int gy = cellOf(out.y0 - reach); gy <= cellOf(bottom + reach); ++gy)
    for (int gx = cellOf(out.x0 - reach); gx <= cellOf(right + reach); ++gx) {
      const float cornerX = float(gx * kGrainCellUm), cornerY = float(gy * kGrainCellUm);
      const auto [darkest, brightest] = light.range(cornerX, cornerY, cornerX + kGrainCellUm, cornerY + kGrainCellUm);
      const uint64_t place = mix(mix(mix(seed, uint32_t(gx)), uint32_t(gy)), uint64_t(layer));
      for (const Kind& k : kinds) {
        const float ceiling = m.activation(brightest - k.logH);
        if (ceiling <= 0) continue;
        const float certain = 0.9999f * m.activation(darkest - k.logH);  // below this no lookup is needed
        const uint64_t name = mix(place, k.salt);
        const float inverseRadius = 1 / (k.radius * invCell);
        Random random{name};
        float threshold = 0;
        for (uint32_t n = 0; threshold < ceiling;) {
          int kept = 0;
          while (kept < kBatch) {  // thresholds in rising order; keeps only grains that would develop
            const uint64_t a = random.next();
            threshold += waiting(uint32_t(a >> 32)) * k.meanWait;
            if (threshold >= ceiling) break;
            batch[kept] = {threshold, n++, random.next()};
            kept += float(a & 0xffffff) * 0x1p-24f < k.develops;
          }
          for (int i = 0; i < kept; ++i) {
            const uint64_t b = batch[i].place;
            const float x = cornerX + float(int(b & 0xffff)) * float(kGrainCellUm / 65536), y = cornerY + float(int(b >> 16 & 0xffff)) * float(kGrainCellUm / 65536);
            float each = k.share[64];
            if (certain < 0.998f) {  // above that every share is the last one
              const float active = m.activation(light.at(x, y) - k.logH);
              if (batch[i].threshold >= active) continue;
              const float at = active * 64;
              const int step = int(at);
              each = k.share[step] + (at - step) * (k.share[step + 1] - k.share[step]);
            } else if (batch[i].threshold >= certain && batch[i].threshold >= m.activation(light.at(x, y) - k.logH)) continue;
            const int size = int(b >> 58);
            const float radius = k.radius * m.radiusFactor[size], dye = k.dye * m.dyeFactor[size] * each;
            if (seen) seen->push_back({x, y, radius, float(dye * out.cell * out.cell), mix(name, batch[i].n)});
            deposit((x - offsetX) * invCell, (y - offsetY) * invCell, radius * invCell, inverseFactor[size] * inverseRadius, dye);
          }
        }
      }
    }
}
}  // namespace darkroom
