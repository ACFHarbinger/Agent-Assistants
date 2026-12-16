// Qt-free C++17 core for the native dashboard Inspect screen (#224). See inspect_model.hpp.
#include "inspect_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>

namespace rp::dashboard::inspect {

namespace {

constexpr int kChangedThreshold = 8;

// float math mirrors the web Float32Array pipelines.
float on_white(int c, int a) { return a == 255 ? static_cast<float>(c) : (c * a + 255.0f * (255 - a)) / 255.0f; }

std::vector<float> flat_rgb(const Img& img) {
  const std::size_t n = static_cast<std::size_t>(img.width) * img.height;
  std::vector<float> out(n * 3);
  for (std::size_t i = 0; i < n; ++i) {
    const int a = img.data[i * 4 + 3];
    out[i * 3] = on_white(img.data[i * 4], a);
    out[i * 3 + 1] = on_white(img.data[i * 4 + 1], a);
    out[i * 3 + 2] = on_white(img.data[i * 4 + 2], a);
  }
  return out;
}

std::vector<float> luma_of(const std::vector<float>& rgb) {
  const std::size_t n = rgb.size() / 3;
  std::vector<float> out(n);
  for (std::size_t i = 0; i < n; ++i) {
    out[i] = 0.2126f * rgb[i * 3] + 0.7152f * rgb[i * 3 + 1] + 0.0722f * rgb[i * 3 + 2];
  }
  return out;
}

std::vector<float> prewitt_magnitude(const std::vector<float>& g, int w, int h) {
  std::vector<float> out(static_cast<std::size_t>(w) * h);
  for (int y = 0; y < h; ++y) {
    const int y0 = std::max(0, y - 1) * w;
    const int y1 = y * w;
    const int y2 = std::min(h - 1, y + 1) * w;
    for (int x = 0; x < w; ++x) {
      const int xm = std::max(0, x - 1);
      const int xp = std::min(w - 1, x + 1);
      const float gx =
          (g[y0 + xp] + g[y1 + xp] + g[y2 + xp] - g[y0 + xm] - g[y1 + xm] - g[y2 + xm]) / 3.0f;
      const float gy =
          (g[y2 + xm] + g[y2 + x] + g[y2 + xp] - g[y0 + xm] - g[y0 + x] - g[y0 + xp]) / 3.0f;
      out[y1 + x] = std::sqrt(gx * gx + gy * gy);
    }
  }
  return out;
}

float ssim_luma(const std::vector<float>& a, const std::vector<float>& b, int w, int h) {
  constexpr int kWin = 8;
  constexpr int kStride = 4;
  const float c1 = 0.01f * 0.01f * 255.0f * 255.0f;
  const float c2 = 0.03f * 0.03f * 255.0f * 255.0f;
  const int ww = std::min(kWin, w);
  const int wh = std::min(kWin, h);
  const float cnt = static_cast<float>(ww * wh);
  float total = 0.0f;
  int windows = 0;
  for (int y = 0; y + wh <= h; y += kStride) {
    for (int x = 0; x + ww <= w; x += kStride) {
      float sa = 0, sb = 0, saa = 0, sbb = 0, sab = 0;
      for (int j = 0; j < wh; ++j) {
        std::size_t p = static_cast<std::size_t>(y + j) * w + x;
        for (int i = 0; i < ww; ++i, ++p) {
          const float va = a[p];
          const float vb = b[p];
          sa += va;
          sb += vb;
          saa += va * va;
          sbb += vb * vb;
          sab += va * vb;
        }
      }
      const float ma = sa / cnt;
      const float mb = sb / cnt;
      const float va = std::max(0.0f, saa / cnt - ma * ma);
      const float vb = std::max(0.0f, sbb / cnt - mb * mb);
      const float cov = sab / cnt - ma * mb;
      total += ((2 * ma * mb + c1) * (2 * cov + c2)) / ((ma * ma + mb * mb + c1) * (va + vb + c2));
      ++windows;
    }
  }
  return windows > 0 ? total / windows : 1.0f;
}

float gmsd_luma(const std::vector<float>& a, const std::vector<float>& b, int w, int h) {
  constexpr float kC = 170.0f;
  const int dw = std::max(1, w / 2);
  const int dh = std::max(1, h / 2);
  auto down = [&](const std::vector<float>& g) {
    std::vector<float> o(static_cast<std::size_t>(dw) * dh);
    for (int y = 0; y < dh; ++y) {
      const int y0 = std::min(h - 1, 2 * y) * w;
      const int y1 = std::min(h - 1, 2 * y + 1) * w;
      for (int x = 0; x < dw; ++x) {
        const int x0 = std::min(w - 1, 2 * x);
        const int x1 = std::min(w - 1, 2 * x + 1);
        o[static_cast<std::size_t>(y) * dw + x] =
            (g[y0 + x0] + g[y0 + x1] + g[y1 + x0] + g[y1 + x1]) / 4.0f;
      }
    }
    return o;
  };
  const std::vector<float> m1 = prewitt_magnitude(down(a), dw, dh);
  const std::vector<float> m2 = prewitt_magnitude(down(b), dw, dh);
  const std::size_t n = m1.size();
  float sum = 0;
  std::vector<float> gms(n);
  for (std::size_t i = 0; i < n; ++i) {
    const float v = (2 * m1[i] * m2[i] + kC) / (m1[i] * m1[i] + m2[i] * m2[i] + kC);
    gms[i] = v;
    sum += v;
  }
  const float mean = sum / static_cast<float>(n);
  float acc = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const float d = gms[i] - mean;
    acc += d * d;
  }
  return std::sqrt(acc / static_cast<float>(n));
}

float linear_lut(int i) {
  static std::vector<float> table;
  if (table.empty()) {
    table.resize(256);
    for (int v = 0; v < 256; ++v) {
      const float c = v / 255.0f;
      table[v] = c <= 0.04045f ? c / 12.92f : std::pow((c + 0.055f) / 1.055f, 2.4f);
    }
  }
  return table[std::clamp(i, 0, 255)];
}

constexpr float kXn = 0.95047f;
constexpr float kZn = 1.08883f;

float lab_f(float t) { return t > 216.0f / 24389.0f ? std::cbrt(t) : (24389.0f / 27.0f * t + 16.0f) / 116.0f; }

void to_lab(float r, float g, float b, float out[3]) {
  const float lr = linear_lut(static_cast<int>(std::lround(r)));
  const float lg = linear_lut(static_cast<int>(std::lround(g)));
  const float lb = linear_lut(static_cast<int>(std::lround(b)));
  const float x = 0.4124564f * lr + 0.3575761f * lg + 0.1804375f * lb;
  const float y = 0.2126729f * lr + 0.7151522f * lg + 0.0721750f * lb;
  const float z = 0.0193339f * lr + 0.1191920f * lg + 0.9503041f * lb;
  const float fx = lab_f(x / kXn);
  const float fy = lab_f(y);
  const float fz = lab_f(z / kZn);
  out[0] = 116.0f * fy - 16.0f;
  out[1] = 500.0f * (fx - fy);
  out[2] = 200.0f * (fy - fz);
}

}  // namespace

bool diff_metrics(const Img& a, const Img& b, DiffMetrics& out) {
  if (!same_size(a, b)) return false;
  const int w = a.width;
  const int h = a.height;
  const std::size_t n = static_cast<std::size_t>(w) * h;
  if (n == 0) {
    out = DiffMetrics{};
    return true;
  }
  const std::vector<float> ra = flat_rgb(a);
  const std::vector<float> rb = flat_rgb(b);
  double abs_sum = 0;
  double sq_sum = 0;
  std::size_t changed = 0;
  double de_sum = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const double dr = std::fabs(ra[i * 3] - rb[i * 3]);
    const double dg = std::fabs(ra[i * 3 + 1] - rb[i * 3 + 1]);
    const double db = std::fabs(ra[i * 3 + 2] - rb[i * 3 + 2]);
    abs_sum += dr + dg + db;
    sq_sum += dr * dr + dg * dg + db * db;
    if (std::max({dr, dg, db}) > kChangedThreshold) ++changed;
    if (dr + dg + db == 0) continue;
    float la[3], lb[3];
    to_lab(ra[i * 3], ra[i * 3 + 1], ra[i * 3 + 2], la);
    to_lab(rb[i * 3], rb[i * 3 + 1], rb[i * 3 + 2], lb);
    const double dl = la[0] - lb[0];
    const double da = la[1] - lb[1];
    const double dbb = la[2] - lb[2];
    de_sum += std::sqrt(dl * dl + da * da + dbb * dbb);
  }
  const double mse = sq_sum / (n * 3);
  out.mae = abs_sum / (n * 3);
  out.psnr = mse == 0 ? 99.0 : std::min(99.0, 10.0 * std::log10((255.0 * 255.0) / mse));
  const std::vector<float> ga = luma_of(ra);
  const std::vector<float> gb = luma_of(rb);
  out.ssim = ssim_luma(ga, gb, w, h);
  out.gmsd = gmsd_luma(ga, gb, w, h);
  out.delta_e = de_sum / n;
  out.changed_pct = (static_cast<double>(changed) / n) * 100.0;
  return true;
}

Img sobel_edges(const Img& img) {
  const int w = img.width;
  const int h = img.height;
  const std::vector<float> g = luma_of(flat_rgb(img));
  std::vector<float> mag(static_cast<std::size_t>(w) * h);
  float max = 0;
  for (int y = 0; y < h; ++y) {
    const int y0 = std::max(0, y - 1) * w;
    const int y1 = y * w;
    const int y2 = std::min(h - 1, y + 1) * w;
    for (int x = 0; x < w; ++x) {
      const int xm = std::max(0, x - 1);
      const int xp = std::min(w - 1, x + 1);
      const float gx =
          g[y0 + xp] + 2 * g[y1 + xp] + g[y2 + xp] - g[y0 + xm] - 2 * g[y1 + xm] - g[y2 + xm];
      const float gy =
          g[y2 + xm] + 2 * g[y2 + x] + g[y2 + xp] - g[y0 + xm] - 2 * g[y0 + x] - g[y0 + xp];
      const float m = std::sqrt(gx * gx + gy * gy);
      mag[y1 + x] = m;
      if (m > max) max = m;
    }
  }
  Img out;
  out.width = w;
  out.height = h;
  out.data.resize(static_cast<std::size_t>(w) * h * 4);
  const float k = max > 0 ? 255.0f / max : 0.0f;
  for (std::size_t i = 0; i < mag.size(); ++i) {
    const auto v = static_cast<std::uint8_t>(std::lround(mag[i] * k));
    out.data[i * 4] = v;
    out.data[i * 4 + 1] = v;
    out.data[i * 4 + 2] = v;
    out.data[i * 4 + 3] = 255;
  }
  return out;
}

Img edge_overlay(const Img& edges_a, const Img& edges_b) {
  if (!same_size(edges_a, edges_b) || edges_a.width <= 0 || edges_a.height <= 0) return {};
  const int w = edges_a.width;
  const int h = edges_a.height;
  Img out;
  out.width = w;
  out.height = h;
  out.data.resize(static_cast<std::size_t>(w) * h * 4);
  const std::size_t n = static_cast<std::size_t>(w) * h;
  for (std::size_t i = 0; i < n; ++i) {
    const std::size_t p = i * 4;
    const int ea = edges_a.data[p];
    const int eb = edges_b.data[p];
    const int shared = std::min(ea, eb);
    const int only_a = std::max(0, ea - eb);
    const int only_b = std::max(0, eb - ea);
    const int base = static_cast<int>(std::lround(shared * 0.55));
    out.data[p] = static_cast<std::uint8_t>(std::min(255, base + only_b));
    out.data[p + 1] = static_cast<std::uint8_t>(
        std::min(255, base + static_cast<int>(std::lround(only_a * 0.9)) + static_cast<int>(std::lround(only_b * 0.3))));
    out.data[p + 2] = static_cast<std::uint8_t>(
        std::min(255, base + only_a + static_cast<int>(std::lround(only_b * 0.43))));
    out.data[p + 3] = 255;
  }
  return out;
}

Img edge_diff(const Img& edges_a, const Img& edges_b) {
  if (!same_size(edges_a, edges_b) || edges_a.width <= 0 || edges_a.height <= 0) return {};
  const int w = edges_a.width;
  const int h = edges_a.height;
  Img out;
  out.width = w;
  out.height = h;
  out.data.resize(static_cast<std::size_t>(w) * h * 4);
  const std::size_t n = static_cast<std::size_t>(w) * h;
  for (std::size_t i = 0; i < n; ++i) {
    const std::size_t p = i * 4;
    const auto d = static_cast<std::uint8_t>(std::abs(edges_a.data[p] - edges_b.data[p]));
    out.data[p] = d;
    out.data[p + 1] = d;
    out.data[p + 2] = d;
    out.data[p + 3] = 255;
  }
  return out;
}

Img diff_heatmap(const Img& a, const Img& b, double gain) {
  const int w = a.width;
  const int h = a.height;
  Img out;
  out.width = w;
  out.height = h;
  out.data.assign(static_cast<std::size_t>(w) * h * 4, 0);
  if (!same_size(a, b)) return out;
  const std::vector<float> ra = flat_rgb(a);
  const std::vector<float> rb = flat_rgb(b);
  const std::size_t n = static_cast<std::size_t>(w) * h;
  const double use_gain = gain <= 0 ? 4.0 : gain;
  for (std::size_t i = 0; i < n; ++i) {
    const double d = std::max({std::fabs(ra[i * 3] - rb[i * 3]), std::fabs(ra[i * 3 + 1] - rb[i * 3 + 1]),
                               std::fabs(ra[i * 3 + 2] - rb[i * 3 + 2])});
    if (d == 0) continue;
    const double t = std::min(1.0, (d / 255.0) * use_gain);
    double r, g, bl;
    if (t < 0.5) {
      const double u = t * 2;
      r = 255 * u;
      g = 255 * u;
      bl = 255 * (1 - u);
    } else {
      const double u = (t - 0.5) * 2;
      r = 255;
      g = 255 * (1 - u);
      bl = 0;
    }
    out.data[i * 4] = static_cast<std::uint8_t>(std::lround(r));
    out.data[i * 4 + 1] = static_cast<std::uint8_t>(std::lround(g));
    out.data[i * 4 + 2] = static_cast<std::uint8_t>(std::lround(bl));
    out.data[i * 4 + 3] = 255;
  }
  return out;
}

Img diff_abs(const Img& a, const Img& b, double gain) {
  const int w = a.width;
  const int h = a.height;
  Img out;
  out.width = w;
  out.height = h;
  out.data.assign(static_cast<std::size_t>(w) * h * 4, 0);
  if (!same_size(a, b) || w <= 0 || h <= 0) return out;
  const std::vector<float> ra = flat_rgb(a);
  const std::vector<float> rb = flat_rgb(b);
  const std::size_t n = static_cast<std::size_t>(w) * h;
  const double use_gain = gain <= 0 ? 4.0 : gain;
  for (std::size_t i = 0; i < n; ++i) {
    const double dr = std::fabs(ra[i * 3] - rb[i * 3]) * use_gain;
    const double dg = std::fabs(ra[i * 3 + 1] - rb[i * 3 + 1]) * use_gain;
    const double db = std::fabs(ra[i * 3 + 2] - rb[i * 3 + 2]) * use_gain;
    out.data[i * 4] = static_cast<std::uint8_t>(std::clamp<long>(std::lround(dr), 0, 255));
    out.data[i * 4 + 1] = static_cast<std::uint8_t>(std::clamp<long>(std::lround(dg), 0, 255));
    out.data[i * 4 + 2] = static_cast<std::uint8_t>(std::clamp<long>(std::lround(db), 0, 255));
    out.data[i * 4 + 3] = 255;
  }
  return out;
}

Img fit_to_size(const Img& img, int width, int height) {
  Img out;
  out.width = width;
  out.height = height;
  out.data.assign(static_cast<std::size_t>(width) * height * 4, 0);
  if (img.width <= 0 || img.height <= 0) return out;
  for (int y = 0; y < height; ++y) {
    const int sy = std::min(img.height - 1, static_cast<int>(((y + 0.5) * img.height) / height));
    for (int x = 0; x < width; ++x) {
      const int sx = std::min(img.width - 1, static_cast<int>(((x + 0.5) * img.width) / width));
      const std::size_t s = (static_cast<std::size_t>(sy) * img.width + sx) * 4;
      const std::size_t d = (static_cast<std::size_t>(y) * width + x) * 4;
      out.data[d] = img.data[s];
      out.data[d + 1] = img.data[s + 1];
      out.data[d + 2] = img.data[s + 2];
      out.data[d + 3] = img.data[s + 3];
    }
  }
  return out;
}

}  // namespace rp::dashboard::inspect
