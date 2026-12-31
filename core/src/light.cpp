#include "light.hpp"

#include <algorithm>
#include <cmath>
#include <queue>

namespace darkroom {
namespace {
constexpr double kNarrowest = 8;   // nm, standard deviation of the narrowest spectrum tried
constexpr double kUpward = 0.3;    // upward curve at which the matrix has taken over
constexpr double kWidest = 12;     // steepest upward curve tried
double position(int band) { return (380 + kStep * band - 560) / 100; }

struct Solver {
  Spectrum illuminant;
  const std::array<Spectrum, 3>& observer;

  Vec3 values(const Vec3& k, Spectrum& s) const {
    Vec3 v{};
    for (int i = 0; i < kBands; ++i) {
      const double t = position(i);
      s[i] = illuminant[i] * std::exp(std::clamp(k[0] * t * t + k[1] * t + k[2], -80.0, 40.0));
      for (int c = 0; c < 3; ++c) v[c] += s[i] * observer[c][i] * kStep;
    }
    return v;
  }
  // Damped Newton for a spectrum with these values, starting from k. True when it fits.
  bool solve(const Vec3& want, Vec3& k, Spectrum& s) const {
    auto miss = [&](const Vec3& v) { return Vec3{v[0] - want[0], v[1] - want[1], v[2] - want[2]}; };
    auto size = [](const Vec3& r) { return std::sqrt(r[0] * r[0] + r[1] * r[1] + r[2] * r[2]); };
    Vec3 r = miss(values(k, s));
    double best = size(r), damping = 1e-4;
    for (int step = 0; step < 60 && best > 1e-6; ++step) {
      double slope[3][3]{};
      for (int i = 0; i < kBands; ++i) {
        const double t = position(i), by[3] = {t * t, t, 1};
        for (int c = 0; c < 3; ++c)
          for (int j = 0; j < 3; ++j) slope[c][j] += s[i] * by[j] * observer[c][i] * kStep;
      }
      Mat a{};
      Vec b{};
      for (int i = 0; i < 3; ++i) {
        for (int j = 0; j < 3; ++j) {
          for (int c = 0; c < 3; ++c) a[i][j] += slope[c][i] * slope[c][j];
          b[i] += slope[j][i] * r[j];
        }
        a[i][i] *= 1 + damping;
        a[i][i] += 1e-14;
      }
      Vec change;
      try {
        change = multiply(inverse(a), b);
      } catch (const std::exception&) {
        return false;
      }
      const Vec3 next{k[0] - change[0], k[1] - change[1], k[2] - change[2]};
      Spectrum trial;
      const Vec3 nr = miss(values(next, trial));
      if (double e = size(nr); e < best) {
        best = e, k = next, s = trial, r = nr, damping = std::max(damping / 10, 1e-12);
      } else if ((damping *= 10) > 1e8) {
        break;
      }
    }
    return best < 1e-5 && k[0] > -5000 / (kNarrowest * kNarrowest) && k[0] < kWidest;
  }
};
}  // namespace

SpectralLight::SpectralLight(const Engine& e) : nodes_(size_t(kSide) * kSide) {
  Spectrum lamp = e.greyPatch();
  Solver solver{lamp, e.profiles().xyzbar};
  const Vec white = e.balanceWhite();
  const double sum = white[0] + white[1] + white[2];
  whiteX_ = float(white[0] / sum), whiteY_ = float(white[1] / sum);
  Spectrum s;
  Vec3 start{};
  const Vec3 v = solver.values(start, s);
  start[2] = -std::log(v[0] + v[1] + v[2]);
  solver.values(start, s);
  const Vec3 onWhite = e.layerExposure(s);
  Vec3 scale;  // a white of Y = 1 exposes every layer to 1 / 0.18, grey being 1
  for (int c = 0; c < 3; ++c) scale[c] = 1 / (0.18 * sum * onWhite[c]);

  // Outward from white, each node starting from its neighbour's answer.
  std::vector<Vec3> answer(nodes_.size());
  std::vector<uint8_t> seen(nodes_.size());
  std::queue<int> next;
  auto place = [&](int i) { return std::array<double, 2>{(i % kSide) * double(kMaxX) / (kSide - 1), (i / kSide) * double(kMaxY) / (kSide - 1)}; };
  const int centre = int(std::lround(whiteY_ / kMaxY * (kSide - 1))) * kSide + int(std::lround(whiteX_ / kMaxX * (kSide - 1)));
  answer[centre] = start, seen[centre] = 1;
  next.push(centre);
  while (!next.empty()) {
    const int i = next.front();
    next.pop();
    const auto [x, y] = place(i);
    Vec3 k = answer[i];
    if (!solver.solve({x, y, 1 - x - y}, k, s)) {
      seen[i] = 0;  // another neighbour may still start it better
      continue;
    }
    const Vec3 h = e.layerExposure(s), added = multiply(e.layerFit().matrix, Vec3{x, y, 1 - x - y});
    nodes_[i].fitted = true;
    // Purples hold two separate lights. One curve can only imitate that by rising at the unseen ends
    // of the spectrum, so hand over to the fitted matrix, which adds lights correctly.
    double share = std::clamp(k[0] / kUpward, 0.0, 1.0);
    share *= share * (3 - 2 * share);
    for (int c = 0; c < 3; ++c) nodes_[i].layers[c] = float((1 - share) * h[c] * scale[c] + share * std::max(0.0, added[c]));
    const int px = i % kSide, py = i / kSide;
    for (auto [dx, dy] : {std::pair{1, 0}, {-1, 0}, {0, 1}, {0, -1}}) {
      if (px + dx < 0 || px + dx >= kSide || py + dy < 0 || py + dy >= kSide) continue;
      const int j = i + dy * kSide + dx;
      if (!seen[j]) seen[j] = 1, answer[j] = k, next.push(j);
    }
  }
  // Everything else takes the value of the nearest fitted colour on the way to white.
  std::vector<Node> filled = nodes_;
  for (int i = 0; i < int(nodes_.size()); ++i) {
    if (nodes_[i].fitted) continue;
    const auto [x, y] = place(i);
    for (double t = 0; t <= 1; t += 0.005) {
      const double fx = (x + t * (whiteX_ - x)) / kMaxX * (kSide - 1), fy = (y + t * (whiteY_ - y)) / kMaxY * (kSide - 1);
      const int ix = std::min(int(fx), kSide - 2), iy = std::min(int(fy), kSide - 2);
      const Node *a = &nodes_[size_t(iy) * kSide + ix], *b = a + kSide;
      if (!(a[0].fitted && a[1].fitted && b[0].fitted && b[1].fitted)) continue;
      const float u = float(fx - ix), w = float(fy - iy);
      for (int c = 0; c < 3; ++c)
        filled[i].layers[c] = (1 - w) * ((1 - u) * a[0].layers[c] + u * a[1].layers[c]) + w * ((1 - u) * b[0].layers[c] + u * b[1].layers[c]);
      break;
    }
  }
  nodes_ = std::move(filled);
}

bool SpectralLight::apply(const float* xyz, float* layers) const {
  const float sum = xyz[0] + xyz[1] + xyz[2];
  if (!(sum > 0)) {
    layers[0] = layers[1] = layers[2] = 0;
    return false;
  }
  float x = xyz[0] / sum, y = xyz[1] / sum, keep = 1;
  const float dx = x - whiteX_, dy = y - whiteY_;
  if (x < 0) keep = std::min(keep, -whiteX_ / dx);
  if (x > kMaxX) keep = std::min(keep, (kMaxX - whiteX_) / dx);
  if (y < 0) keep = std::min(keep, -whiteY_ / dy);
  if (y > kMaxY) keep = std::min(keep, (kMaxY - whiteY_) / dy);
  x = whiteX_ + keep * dx, y = whiteY_ + keep * dy;
  const float fx = std::clamp(x / kMaxX * (kSide - 1), 0.f, float(kSide - 1)), fy = std::clamp(y / kMaxY * (kSide - 1), 0.f, float(kSide - 1));
  const int ix = std::min(int(fx), kSide - 2), iy = std::min(int(fy), kSide - 2);
  const float u = fx - ix, w = fy - iy;
  const Node *a = &nodes_[size_t(iy) * kSide + ix], *b = a + kSide;
  for (int c = 0; c < 3; ++c)
    layers[c] = sum * ((1 - w) * ((1 - u) * a[0].layers[c] + u * a[1].layers[c]) + w * ((1 - u) * b[0].layers[c] + u * b[1].layers[c]));
  return keep == 1 && (a[0].fitted || a[1].fitted || b[0].fitted || b[1].fitted);
}
}  // namespace darkroom
