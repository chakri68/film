#include "scene.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace darkroom {
Mat multiply(const Mat& a, const Mat& b) {
  Mat r{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j)
      for (int k = 0; k < 3; ++k) r[i][j] += a[i][k] * b[k][j];
  return r;
}
Vec multiply(const Mat& a, const Vec& v) {
  Vec r{};
  for (int i = 0; i < 3; ++i) r[i] = a[i][0] * v[0] + a[i][1] * v[1] + a[i][2] * v[2];
  return r;
}
Mat inverse(const Mat& m) {
  auto cof = [&](int r, int c) {
    int a = (r + 1) % 3, b = (r + 2) % 3, x = (c + 1) % 3, y = (c + 2) % 3;
    return m[a][x] * m[b][y] - m[a][y] * m[b][x];
  };
  double det = m[0][0] * cof(0, 0) + m[0][1] * cof(0, 1) + m[0][2] * cof(0, 2);
  if (std::abs(det) < 1e-12) throw std::runtime_error("The colour matrix cannot be inverted.");
  Mat r{};
  for (int i = 0; i < 3; ++i)
    for (int j = 0; j < 3; ++j) r[j][i] = cof(i, j) / det;
  return r;
}
Mat adaptation(const Vec& from, const Vec& to) {
  const Mat b{{{0.8951, 0.2664, -0.1614}, {-0.7502, 1.7135, 0.0367}, {0.0389, -0.0685, 1.0296}}};
  Vec f = multiply(b, from), t = multiply(b, to);
  Mat scale{};
  for (int i = 0; i < 3; ++i) scale[i][i] = t[i] / f[i];
  return multiply(inverse(b), multiply(scale, b));
}

std::array<double, 2> gateMm(int w, int h) {
  const double gw = w >= h ? 36 : 24, gh = w >= h ? 24 : 36, s = std::min(gw / w, gh / h);
  return {w * s, h * s};
}
Scene sceneFromSrgb(const uint8_t* rgba, int width, int height) {
  if (!rgba || width < 16 || height < 16) throw std::runtime_error("The picture is too small.");
  Scene s;
  s.width = width, s.height = height;
  s.toXyz = {{{0.4124564, 0.3575761, 0.1804375}, {0.2126729, 0.7151522, 0.0721750}, {0.0193339, 0.1191920, 0.9503041}}};
  float table[256];
  for (int i = 0; i < 256; ++i) {
    double v = i / 255.0;
    table[i] = float(v <= 0.04045 ? v / 12.92 : std::pow((v + 0.055) / 1.055, 2.4));
  }
  const size_t n = size_t(width) * height;
  s.rgb.resize(3 * n), s.clip.resize(n);
  for (size_t i = 0; i < n; ++i)
    for (int c = 0; c < 3; ++c) {
      const uint8_t v = rgba[4 * i + c];
      s.rgb[3 * i + c] = table[v];
      if (v >= 254) s.clip[i] |= uint8_t(1 << c);
    }
  return s;
}
double Scene::umPerPixel() const { return gateMm(width, height)[0] * 1000 / width; }

void demosaic(const std::vector<float>& in, const std::vector<uint8_t>& clipped, const std::array<Site, 4>& cfa, int W,
              int H, std::vector<float>& rgb, std::vector<uint8_t>& clip) {
  rgb.assign(size_t(W) * H * 3, 0);
  clip.assign(size_t(W) * H, 0);
  if (W < 5 || H < 5) throw std::runtime_error("The image is too small to demosaic.");
  std::array<size_t, 5> row;
  for (int y = 0; y < H; ++y) {
    auto mirror = [](int i, int n) { return i < 0 ? -i : i >= n ? 2 * n - 2 - i : i; };
    for (int k = 0; k < 5; ++k) row[k] = size_t(mirror(y + k - 2, H)) * W;
    for (int x = 0; x < W; ++x) {
      std::array<int, 5> col;
      for (int k = 0; k < 5; ++k) col[k] = mirror(x + k - 2, W);
      auto at = [&](int dy, int dx) { return in[row[dy + 2] + col[dx + 2]]; };
      auto hot = [&](int dy, int dx) { return clipped[row[dy + 2] + col[dx + 2]] != 0; };
      const Site here = cfa[(y & 1) * 2 + (x & 1)], beside = cfa[(y & 1) * 2 + (~x & 1)];
      const float c = at(0, 0);
      const float ew = at(0, -1) + at(0, 1), ns = at(-1, 0) + at(1, 0);
      const float ew2 = at(0, -2) + at(0, 2), ns2 = at(-2, 0) + at(2, 0);
      const float diag = at(-1, -1) + at(-1, 1) + at(1, -1) + at(1, 1);
      const bool hEw = hot(0, -1) || hot(0, 1), hNs = hot(-1, 0) || hot(1, 0), hC = hot(0, 0);
      const bool hDiag = hot(-1, -1) || hot(-1, 1) || hot(1, -1) || hot(1, 1);
      const bool sharp = !(hC || hEw || hNs || hDiag || hot(0, -2) || hot(0, 2) || hot(-2, 0) || hot(2, 0));
      float v[3];
      bool h[3];
      v[int(here)] = c;
      h[int(here)] = hC;
      if (here == Site::G) {
        const int a = int(beside), b = 2 - a;  // red and blue are 0 and 2
        v[a] = sharp ? (5 * c + 4 * ew - diag - ew2 + 0.5f * ns2) / 8 : ew / 2;
        v[b] = sharp ? (5 * c + 4 * ns - diag - ns2 + 0.5f * ew2) / 8 : ns / 2;
        h[a] = hEw, h[b] = hNs;
      } else {
        const int b = 2 - int(here);
        v[1] = sharp ? (4 * c + 2 * (ew + ns) - ew2 - ns2) / 8 : (ew + ns) / 4;
        v[b] = sharp ? (6 * c + 2 * diag - 1.5f * (ew2 + ns2)) / 8 : diag / 4;
        h[1] = hEw || hNs, h[b] = hDiag;
      }
      const size_t i = size_t(y) * W + x;
      for (int k = 0; k < 3; ++k) rgb[3 * i + k] = v[k];
      clip[i] = uint8_t(h[0] | h[1] << 1 | h[2] << 2);
    }
  }
}

namespace {
constexpr int kCell = 32;
// Local light colour (balanced channel / mean of channels) from unclipped mid and bright pixels.
struct ColourField {
  int w = 0, h = 0;
  std::vector<std::array<float, 3>> q;
  std::array<float, 3> at(int x, int y) const {
    float fx = std::clamp((x + 0.5f) / kCell - 0.5f, 0.f, float(w - 1)), fy = std::clamp((y + 0.5f) / kCell - 0.5f, 0.f, float(h - 1));
    int x0 = int(fx), y0 = int(fy), x1 = std::min(x0 + 1, w - 1), y1 = std::min(y0 + 1, h - 1);
    float tx = fx - x0, ty = fy - y0;
    std::array<float, 3> r;
    for (int c = 0; c < 3; ++c)
      r[c] = (1 - ty) * ((1 - tx) * q[y0 * w + x0][c] + tx * q[y0 * w + x1][c]) + ty * ((1 - tx) * q[y1 * w + x0][c] + tx * q[y1 * w + x1][c]);
    return r;
  }
};
ColourField colourField(const Scene& s) {
  ColourField f;
  f.w = (s.width + kCell - 1) / kCell, f.h = (s.height + kCell - 1) / kCell;
  std::vector<std::array<double, 3>> sum(size_t(f.w) * f.h);
  std::vector<double> weight(sum.size());
  for (int y = 0; y < s.height; ++y)
    for (int x = 0; x < s.width; ++x) {
      size_t i = size_t(y) * s.width + x;
      if (s.clip[i]) continue;
      double u[3], mean = 0;
      for (int c = 0; c < 3; ++c) mean += u[c] = s.rgb[3 * i + c] / s.neutral[c] / 3, u[c] *= 3;
      if (mean < 0.2) continue;
      size_t cell = size_t(y / kCell) * f.w + x / kCell;
      for (int c = 0; c < 3; ++c) sum[cell][c] += u[c];
      weight[cell] += 1;
    }
  // Grow outward into cells with no usable light, nearest known colours first.
  for (bool grew = true; grew;) {
    grew = false;
    auto nextSum = sum;
    auto nextWeight = weight;
    for (int y = 0; y < f.h; ++y)
      for (int x = 0; x < f.w; ++x) {
        size_t i = size_t(y) * f.w + x;
        if (weight[i] > 0) continue;
        std::array<double, 3> a{};
        double n = 0;
        for (int dy = -1; dy <= 1; ++dy)
          for (int dx = -1; dx <= 1; ++dx) {
            int yy = y + dy, xx = x + dx;
            if (yy < 0 || xx < 0 || yy >= f.h || xx >= f.w) continue;
            size_t j = size_t(yy) * f.w + xx;
            if (weight[j] <= 0) continue;
            for (int c = 0; c < 3; ++c) a[c] += sum[j][c] / weight[j];
            n += 1;
          }
        if (n > 0) nextSum[i] = a, nextWeight[i] = n, grew = true;
      }
    sum.swap(nextSum);
    weight.swap(nextWeight);
  }
  f.q.resize(sum.size());
  for (size_t i = 0; i < sum.size(); ++i) {
    double mean = (sum[i][0] + sum[i][1] + sum[i][2]) / 3;
    for (int c = 0; c < 3; ++c) f.q[i][c] = weight[i] > 0 && mean > 0 ? float(std::clamp(sum[i][c] / mean, 0.25, 3.0)) : 1.f;
  }
  return f;
}
}  // namespace

std::vector<Extension> extendHighlights(const Scene& s, double capEV) {
  std::vector<Extension> out;
  if (capEV <= 0 || std::none_of(s.clip.begin(), s.clip.end(), [](uint8_t c) { return c != 0; })) return out;
  const int W = s.width, H = s.height;
  // Chamfer distance, in pixels, to the nearest pixel with a surviving channel.
  std::vector<float> d(size_t(W) * H);
  for (size_t i = 0; i < d.size(); ++i) d[i] = s.clip[i] == 7 ? 1e9f : 0.f;
  auto relax = [&](size_t i, int x, int y, int dx, int dy, float cost) {
    if (x + dx < 0 || x + dx >= W || y + dy < 0 || y + dy >= H) return;
    d[i] = std::min(d[i], d[i + ptrdiff_t(dy) * W + dx] + cost);
  };
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x)
      if (size_t i = size_t(y) * W + x; d[i] > 0)
        relax(i, x, y, -1, 0, 1), relax(i, x, y, 0, -1, 1), relax(i, x, y, -1, -1, 1.4142f), relax(i, x, y, 1, -1, 1.4142f);
  for (int y = H - 1; y >= 0; --y)
    for (int x = W - 1; x >= 0; --x)
      if (size_t i = size_t(y) * W + x; d[i] > 0)
        relax(i, x, y, 1, 0, 1), relax(i, x, y, 0, 1, 1), relax(i, x, y, 1, 1, 1.4142f), relax(i, x, y, -1, 1, 1.4142f);

  const ColourField field = colourField(s);
  const float um = float(s.umPerPixel()), limit = float(std::exp2(capEV));
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const size_t i = size_t(y) * W + x;
      const uint8_t clip = s.clip[i];
      if (!clip) continue;
      const auto q = field.at(x, y);
      float u[3], level = 0;
      for (int c = 0; c < 3; ++c) u[c] = float(s.rgb[3 * i + c] / s.neutral[c]);
      if (clip == 7) {
        // The least light of this colour that would clip every channel, then a rise that
        // starts at zero on the edge: a quarter stop per doubling of depth beyond 20 um.
        for (int c = 0; c < 3; ++c) level = std::max(level, u[c] / q[c]);
        level *= std::exp2(std::min(float(capEV), 0.25f * std::log2(1 + std::min(d[i], 1e6f) * um / 20)));
      } else {
        int n = 0;
        for (int c = 0; c < 3; ++c)
          if (!(clip >> c & 1)) level += u[c] / q[c], ++n;
        level /= n;
      }
      Extension e{uint32_t(i), {}};
      for (int c = 0; c < 3; ++c) {
        float v = s.rgb[3 * i + c];
        if (clip >> c & 1) v = std::clamp(float(level * q[c] * s.neutral[c]), v, std::max(v, v * limit));
        e.rgb[c] = v;
      }
      out.push_back(e);
    }
  return out;
}
}  // namespace darkroom
