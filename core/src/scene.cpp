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
float GainMap::at(float x, float y) const {
  const float fx = std::clamp(x * width - 0.5f, 0.f, float(width - 1)), fy = std::clamp(y * height - 0.5f, 0.f, float(height - 1));
  const int x0 = int(fx), y0 = int(fy), x1 = std::min(x0 + 1, width - 1), y1 = std::min(y0 + 1, height - 1);
  const float u = fx - x0, w = fy - y0, *a = &stops[size_t(y0) * width], *b = &stops[size_t(y1) * width];
  return (1 - w) * ((1 - u) * a[x0] + u * a[x1]) + w * ((1 - u) * b[x0] + u * b[x1]);
}
void GainMap::balance() {
  if (stops.empty()) return;
  std::vector<float> sorted = stops;
  const auto low = sorted.begin() + ptrdiff_t(sorted.size() / 10);  // not the very least, which may be noise
  std::nth_element(sorted.begin(), low, sorted.end());
  const float least = *low;
  for (float& s : stops) s -= least;
}
Scene sceneFromPicture(const uint8_t* rgba, int width, int height, Primaries primaries, GainMap gain) {
  if (!rgba || width < 16 || height < 16) throw std::runtime_error("The picture is too small.");
  Scene s;
  s.width = width, s.height = height, s.finished = true;
  if (primaries == Primaries::DisplayP3) s.toXyz = {{{0.4865709, 0.2656677, 0.1982173}, {0.2289746, 0.6917385, 0.0792869}, {0, 0.0451134, 1.0439444}}};
  else s.toXyz = {{{0.4124564, 0.3575761, 0.1804375}, {0.2126729, 0.7151522, 0.0721750}, {0.0193339, 0.1191920, 0.9503041}}};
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
  if (!gain.stops.empty()) {
    gain.balance();
    for (int y = 0; y < height; ++y)
      for (int x = 0; x < width; ++x) {
        const float g = std::exp2(gain.at((x + 0.5f) / width, (y + 0.5f) / height));
        for (float *p = &s.rgb[3 * (size_t(y) * width + x)], *end = p + 3; p < end; ++p) *p = std::max(0.f, (*p + gain.offsetPlain) * g - gain.offsetHdr);
      }
    s.gain = std::move(gain);
  }
  return s;
}
double Scene::umPerPixel() const { return gateMm(width, height)[0] * 1000 / width; }

void demosaic(std::vector<float>& in, const std::vector<uint8_t>& clipped, const std::array<Site, 4>& cfa, const Vec& neutral, int W,
              int H, std::vector<float>& rgb, std::vector<uint8_t>& clip) {
  if (W < 5 || H < 5) throw std::runtime_error("The image is too small to demosaic.");
  rgb.assign(size_t(W) * H * 3, 0);
  clip.assign(size_t(W) * H, 0);
  auto site = [&](int y, int x) { return int(cfa[(y & 1) * 2 + (x & 1)]); };
  // Detail is shared between channels below, which is only right when white reads the same in all.
  float white[3], inverse[3];
  for (int c = 0; c < 3; ++c) white[c] = float(neutral[c]), inverse[c] = float(1 / neutral[c]);
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) in[size_t(y) * W + x] *= inverse[site(y, x)];

  constexpr int R = 3;  // reach
  std::vector<int> column(W + 2 * R);
  auto mirror = [](int i, int n) { return i < 0 ? -i : i >= n ? 2 * n - 2 - i : i; };
  for (int x = -R; x < W + R; ++x) column[x + R] = mirror(x, W);
  std::array<const float*, 2 * R + 1> raw;
  std::array<const float*, 2 * R + 1> out;
  std::array<const uint8_t*, 2 * R + 1> hotRow;
  auto rows = [&](int y) {
    for (int k = -R; k <= R; ++k) {
      const size_t at = size_t(mirror(y + k, H)) * W;
      raw[k + R] = &in[at], out[k + R] = &rgb[3 * at], hotRow[k + R] = &clipped[at];
    }
  };
  auto at = [&](int dy, int x) { return raw[dy + R][column[x + R]]; };
  auto full = [&](int dy, int x, int c) { return out[dy + R][3 * column[x + R] + c]; };
  auto hot = [&](int dy, int x) { return hotRow[dy + R][column[x + R]] != 0; };

  // Green everywhere: four one-sided estimates, trusted by how little changes in their direction.
  for (int y = 0; y < H; ++y) {
    rows(y);
    for (int x = 0; x < W; ++x) {
      float* p = &rgb[3 * (size_t(y) * W + x)];
      const float c = at(0, x);
      const int s = site(y, x);
      p[s] = c;
      if (s == 1) continue;
      const float n = at(-1, x), d = at(1, x), l = at(0, x - 1), r = at(0, x + 1);
      const float across = 0.5f * (std::abs(at(-1, x - 1) - at(-1, x + 1)) + std::abs(at(1, x - 1) - at(1, x + 1))) + std::abs(l - r);
      const float along = 0.5f * (std::abs(at(-1, x - 1) - at(1, x - 1)) + std::abs(at(-1, x + 1) - at(1, x + 1))) + std::abs(n - d);
      float sum = 0, total = 0;
      auto estimate = [&](float near, float same, float far, float change) {
        const float g = change + std::abs(c - same) + std::abs(near - far), w = 1 / (1e-4f + g * g);
        sum += w * (near + 0.5f * (c - same)), total += w;
      };
      estimate(n, at(-2, x), at(-3, x), along);
      estimate(d, at(2, x), at(3, x), along);
      estimate(l, at(0, x - 2), at(0, x - 3), across);
      estimate(r, at(0, x + 2), at(0, x + 3), across);
      p[1] = std::clamp(sum / total, std::min({n, d, l, r}), std::max({n, d, l, r}));
    }
  }
  // Red at blue sites and blue at red sites, from the difference to green on the diagonals.
  for (int y = 0; y < H; ++y) {
    rows(y);
    for (int x = 0; x < W; ++x) {
      const int s = site(y, x);
      if (s == 1) continue;
      float* p = &rgb[3 * (size_t(y) * W + x)];
      const float falling = std::abs(at(-1, x - 1) - at(1, x + 1)), rising = std::abs(at(-1, x + 1) - at(1, x - 1));
      float sum = 0, total = 0;
      for (int dy = -1; dy <= 1; dy += 2)
        for (int dx = -1; dx <= 1; dx += 2) {
          const float g = full(dy, x + dx, 1), w = 1 / (1e-3f + std::abs(p[1] - g) + (dy == dx ? falling : rising));
          sum += w * (at(dy, x + dx) - g), total += w;
        }
      p[2 - s] = p[1] + sum / total;
    }
  }
  // Both at green sites, from the four neighbours. Also marks values that rest on clipped samples.
  for (int y = 0; y < H; ++y) {
    rows(y);
    for (int x = 0; x < W; ++x) {
      const size_t i = size_t(y) * W + x;
      float* p = &rgb[3 * i];
      const int s = site(y, x);
      const bool hSide = hot(0, x - 1) || hot(0, x + 1), hUp = hot(-1, x) || hot(1, x);
      bool h[3];
      h[s] = hot(0, x);
      if (s != 1) {
        h[1] = hSide || hUp;
        h[2 - s] = hot(-1, x - 1) || hot(-1, x + 1) || hot(1, x - 1) || hot(1, x + 1);
      } else {
        const int beside = site(y, x + 1);
        h[beside] = hSide, h[2 - beside] = hUp;
        const float along = std::abs(full(-1, x, 1) - full(1, x, 1)), across = std::abs(full(0, x - 1, 1) - full(0, x + 1, 1));
        float sum[2]{}, total = 0;
        auto use = [&](int dy, int xx, float change) {
          const float g = full(dy, xx, 1), w = 1 / (1e-3f + std::abs(p[1] - g) + change);
          sum[0] += w * (full(dy, xx, 0) - g), sum[1] += w * (full(dy, xx, 2) - g), total += w;
        };
        use(-1, x, along), use(1, x, along), use(0, x - 1, across), use(0, x + 1, across);
        p[0] = p[1] + sum[0] / total, p[2] = p[1] + sum[1] / total;
      }
      clip[i] = uint8_t(h[0] | h[1] << 1 | h[2] << 2);
    }
  }
  for (size_t i = 0; i < rgb.size(); ++i) rgb[i] *= white[i % 3];
}

namespace {
constexpr int kCell = 32;
// Values above kFlatTo are not trusted for colour. Finished pictures flatten their highlights well before
// they clip, which squeezes the channels together and turns orange light yellow.
constexpr float kFlatFrom = 0.7f, kFlatTo = 0.9f;
constexpr float kFadeFrom = 0.871f, kFadeTo = 0.956f;  // 240 and 250 of 255, as light
constexpr float kLeastShare = 0.25f;  // the smallest share a channel can have below
// The plain picture's values under a gain map, which tell how flattened or clipped a pixel is.
struct Plain {
  const Scene& s;
  float gain(int x, int y) const { return s.gain.stops.empty() ? 1.f : std::exp2(s.gain.at((x + 0.5f) / s.width, (y + 0.5f) / s.height)); }
  float value(float v, float gain) const { return gain == 1 ? v : (v + s.gain.offsetHdr) / gain - s.gain.offsetPlain; }
};
// Local light colour (balanced channel / mean of channels) from mid and bright pixels with honest colour.
// Brighter pixels count for more: they are likelier to belong to the thing that clipped.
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
  const Plain plain{s};
  for (int y = 0; y < s.height; ++y)
    for (int x = 0; x < s.width; ++x) {
      size_t i = size_t(y) * s.width + x;
      if (s.clip[i]) continue;
      double u[3], mean = 0;
      for (int c = 0; c < 3; ++c) mean += u[c] = s.rgb[3 * i + c] / s.neutral[c] / 3, u[c] *= 3;
      const float top = plain.value(std::max({s.rgb[3 * i], s.rgb[3 * i + 1], s.rgb[3 * i + 2]}), plain.gain(x, y));
      const double trust = std::clamp((kFlatTo - top) / (kFlatTo - kFlatFrom), 0.f, 1.f) * mean * mean;
      if (mean < 0.1 || trust <= 0) continue;
      size_t cell = size_t(y / kCell) * f.w + x / kCell;
      for (int c = 0; c < 3; ++c) sum[cell][c] += trust * u[c];
      weight[cell] += trust;
    }
  for (size_t i = 0; i < sum.size(); ++i)
    if (weight[i] < 0.1) sum[i] = {}, weight[i] = 0;  // a few stray pixels say little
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
    for (int c = 0; c < 3; ++c) f.q[i][c] = weight[i] > 0 && mean > 0 ? float(std::clamp(sum[i][c] / mean, double(kLeastShare), 3.0)) : 1.f;
  }
  return f;
}
}  // namespace

std::vector<float> reduceNoise(const Scene& s) {
  constexpr int kReach = 5;            // pixels to each side
  constexpr double kAlwaysKept = 0.2;  // some noise in brightness stays, or flat areas look like plastic
  constexpr double kWeight[3] = {1, 2, 1};  // brightness: weak channels, which are the noisy ones, count for little
  const int W = s.width, H = s.height;
  std::vector<float> out(s.rgb.size());
  // Sums over the window's height for each column: three values, then the products rr gg bb rg gb br.
  typedef std::array<double, 9> Sums;
  std::vector<Sums> columns(W);
  auto row = [&](int y, double sign) {
    const float* p = &s.rgb[size_t(y) * W * 3];
    for (int x = 0; x < W; ++x, p += 3) {
      const double v[3] = {p[0], p[1], p[2]};
      for (int c = 0; c < 3; ++c) columns[x][c] += sign * v[c], columns[x][c + 3] += sign * v[c] * v[c], columns[x][c + 6] += sign * v[c] * v[(c + 1) % 3];
    }
  };
  for (int y = 0; y < std::min(kReach, H); ++y) row(y, 1);
  for (int y = 0; y < H; ++y) {
    if (y + kReach < H) row(y + kReach, 1);
    if (y > kReach) row(y - kReach - 1, -1);
    const int rows = std::min(y + kReach, H - 1) - std::max(y - kReach, 0) + 1;
    Sums sum{};
    for (int x = 0; x < std::min(kReach, W); ++x)
      for (int k = 0; k < 9; ++k) sum[k] += columns[x][k];
    double shade = 1;
    for (int x = 0; x < W; ++x) {
      if (x + kReach < W)
        for (int k = 0; k < 9; ++k) sum[k] += columns[x + kReach][k];
      if (x > kReach)
        for (int k = 0; k < 9; ++k) sum[k] -= columns[x - kReach - 1][k];
      if (!s.noise.shading.stops.empty() && x % 16 == 0) shade = std::exp2(s.noise.shading.at((x + 0.5f) / W, (y + 0.5f) / H));
      const size_t i = size_t(y) * W + x;
      if (s.clip[i]) {
        for (int c = 0; c < 3; ++c) out[3 * i + c] = s.rgb[3 * i + c];
        continue;
      }
      const double n = rows * (std::min(x + kReach, W - 1) - std::max(x - kReach, 0) + 1);
      double mean[3], noise[3], varies[3][3], with[3], light = 0, brightness = 0, lightVaries = 0, lightNoise = 0;
      for (int c = 0; c < 3; ++c) {
        mean[c] = sum[c] / n;
        noise[c] = shade * (s.noise.perLight[c] * std::max(0.0, mean[c]) + shade * s.noise.floor[c]);
        light += kWeight[c] * s.rgb[3 * i + c], brightness += kWeight[c] * mean[c], lightNoise += kWeight[c] * kWeight[c] * noise[c];
      }
      for (int c = 0; c < 3; ++c) {
        const int d = (c + 1) % 3;
        varies[c][c] = sum[c + 3] / n - mean[c] * mean[c];
        varies[c][d] = varies[d][c] = sum[c + 6] / n - mean[c] * mean[d];
      }
      for (int c = 0; c < 3; ++c) {
        with[c] = kWeight[0] * varies[c][0] + kWeight[1] * varies[c][1] + kWeight[2] * varies[c][2];
        lightVaries += kWeight[c] * with[c];
      }
      // Detail in brightness, and how each channel follows it here. What a channel does on its own is colour detail.
      const double real = std::max(0.0, lightVaries - lightNoise), keep = real > 0 ? real / lightVaries : 0, step = light - brightness;
      const double spare = brightness > 0 ? std::max(0.0, kAlwaysKept - keep) / brightness : 0;
      for (int c = 0; c < 3; ++c) {
        const double follows = real > 0 ? (with[c] - kWeight[c] * noise[c]) / real * keep : 0;  // small where detail is doubtful
        const double own = varies[c][c] - 2 * follows * with[c] + follows * follows * lightVaries;
        const double ownNoise = noise[c] * (1 - 2 * follows * kWeight[c]) + follows * follows * lightNoise;
        const double colour = own > ownNoise && own > 0 ? std::min(1.0, 1 - ownNoise / own) : 0;
        out[3 * i + c] = float(mean[c] + (follows + spare * mean[c]) * step + colour * (s.rgb[3 * i + c] - mean[c] - follows * step));
      }
    }
  }
  return out;
}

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
  const float um = float(s.umPerPixel());
  const Plain plain{s};
  for (int y = 0; y < H; ++y)
    for (int x = 0; x < W; ++x) {
      const size_t i = size_t(y) * W + x;
      // How far each channel is lost: all or nothing in a RAW file. A finished picture's compression
      // scatters clipped areas over the top few values, so there it fades in, or the noise would show.
      const float gain = plain.gain(x, y), limit = std::max(1.f, float(std::exp2(capEV)) / std::max(1.f, gain));  // recorded extra light counts towards the cap
      float lost[3], any = 0;
      for (int c = 0; c < 3; ++c) {
        lost[c] = s.clip[i] >> c & 1;
        if (s.finished) lost[c] = std::max(lost[c], std::clamp((plain.value(s.rgb[3 * i + c], gain) - kFadeFrom) / (kFadeTo - kFadeFrom), 0.f, 1.f));
        any = std::max(any, lost[c]);
      }
      if (any <= 0) continue;
      auto q = field.at(x, y);
      float u[3], seen = 0, share = 0;
      for (int c = 0; c < 3; ++c) {
        u[c] = float(s.rgb[3 * i + c] / s.neutral[c]);
        // A surviving channel counts by its share of the light. Weak ones are mostly stray light near a lamp.
        seen += (1 - lost[c]) * u[c], share += (1 - lost[c]) * q[c];
      }
      // With none left: the least light of this colour that would clip every channel. A strong colour can need
      // more than the cap allows, so it is mixed with just enough white to fit. Holding each channel within its
      // own limits instead would shift the hue, and turn flames pink.
      const float known = std::min(1.f, share / kLeastShare);
      float level = 0, most = 0;
      if (known < 1) {
        auto fits = [&](float white) {
          level = 0, most = 1e30f;
          for (int c = 0; c < 3; ++c) {
            const float v = q[c] + white * (1 - q[c]);
            level = std::max(level, u[c] / v), most = std::min(most, u[c] * limit / v);
          }
          return level <= most;
        };
        if (!fits(0)) {
          float lo = 0, hi = 1;
          for (int k = 0; k < 10; ++k) (fits(0.5f * (lo + hi)) ? hi : lo) = 0.5f * (lo + hi);
          fits(hi);
          for (float& v : q) v += (1 - known) * hi * (1 - v);
        }
      }
      // From there a rise that starts at zero on the edge: a quarter stop per doubling of depth beyond 20 um.
      level = std::min(most, level * std::exp2(std::min(float(capEV), 0.25f * std::log2(1 + std::min(d[i], 1e6f) * um / 20))));
      if (share > 0) level += known * (seen / share - level);
      Extension e{uint32_t(i), {}};
      for (int c = 0; c < 3; ++c) {
        const float v = s.rgb[3 * i + c];
        e.rgb[c] = lost[c] > 0 ? v + lost[c] * (std::clamp(float(level * q[c] * s.neutral[c]), v, std::max(v, v * limit)) - v) : v;
      }
      out.push_back(e);
    }
  return out;
}
}  // namespace darkroom
