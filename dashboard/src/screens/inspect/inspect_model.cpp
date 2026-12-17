// Qt-free C++17 core for the native dashboard Inspect screen (#224). See inspect_model.hpp.
#include "inspect_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <map>
#include <optional>

namespace rp::dashboard::inspect {

namespace {

std::string hex2(int v) {
  char buf[8];
  std::snprintf(buf, sizeof(buf), "%02x", std::clamp(v, 0, 255));
  return buf;
}

}  // namespace

bool same_size(const Img& a, const Img& b) { return a.width == b.width && a.height == b.height; }

std::string ref_text(const InspectRef& ref) { return ref.root + ":" + ref.path; }

std::optional<InspectRef> parse_ref(const std::string& raw) {
  if (raw.empty()) return std::nullopt;
  const size_t at = raw.find(':');
  if (at == std::string::npos || at == 0 || at == raw.size() - 1) return std::nullopt;
  return InspectRef{raw.substr(0, at), raw.substr(at + 1)};
}

std::string build_inspect_hash(const std::optional<InspectRef>& a, const std::optional<InspectRef>& b,
                               const std::string& worktree) {
  std::string query;
  auto append = [&](const char* key, const std::string& value) {
    if (!query.empty()) query += "&";
    query += std::string(key) + "=" + value;
  };
  if (a) append("a", ref_text(*a));
  if (b) append("b", ref_text(*b));
  if (!worktree.empty()) append("worktree", worktree);
  return std::string("#/inspect") + (query.empty() ? "" : "?" + query);
}

InspectHash parse_inspect_hash(const std::string& hash) {
  InspectHash out;
  std::string text = hash;
  if (!text.empty() && text[0] == '#') text = text.substr(1);
  if (!text.empty() && text[0] == '/') text = text.substr(1);
  const size_t q = text.find('?');
  if (q == std::string::npos) return out;
  const std::string query = text.substr(q + 1);
  size_t pos = 0;
  while (pos <= query.size()) {
    const size_t amp = query.find('&', pos);
    const std::string pair = query.substr(pos, amp == std::string::npos ? std::string::npos : amp - pos);
    const size_t eq = pair.find('=');
    if (eq != std::string::npos) {
      const std::string key = pair.substr(0, eq);
      const std::string value = pair.substr(eq + 1);
      if (key == "a") out.a = parse_ref(value);
      else if (key == "b") out.b = parse_ref(value);
      else if (key == "worktree") out.worktree = value;
    }
    if (amp == std::string::npos) break;
    pos = amp + 1;
  }
  return out;
}

const std::vector<std::pair<Mode, std::string>>& all_modes() {
  static const std::vector<std::pair<Mode, std::string>> modes = {
      {Mode::Side, "Side by side"}, {Mode::Swipe, "Swipe"},     {Mode::Blink, "Blink"},
      {Mode::Diff, "Difference"},   {Mode::Edges, "Edges"},     {Mode::Blend, "Blend"}, {Mode::AOnly, "A only"},
      {Mode::BOnly, "B only"},
  };
  return modes;
}

std::string mode_id(Mode mode) {
  switch (mode) {
    case Mode::Side: return "side";
    case Mode::Swipe: return "swipe";
    case Mode::Blink: return "blink";
    case Mode::Diff: return "diff";
    case Mode::Edges: return "edges";
    case Mode::Blend: return "blend";
    case Mode::AOnly: return "a";
    case Mode::BOnly: return "b";
  }
  return "side";
}

std::optional<Mode> parse_mode(const std::string& id) {
  for (const auto& [mode, label] : all_modes()) {
    (void)label;
    if (mode_id(mode) == id) return mode;
  }
  return std::nullopt;
}

Mode next_mode(Mode current, int step) {
  const auto& modes = all_modes();
  int index = 0;
  for (size_t i = 0; i < modes.size(); ++i) {
    if (modes[i].first == current) index = static_cast<int>(i);
  }
  const int next = (index + step) % static_cast<int>(modes.size());
  return modes[next < 0 ? next + static_cast<int>(modes.size()) : next].first;
}

int panel_count(Mode mode) { return mode == Mode::Side ? 2 : 1; }

std::string diff_style_id(DiffStyle style) {
  switch (style) {
    case DiffStyle::Heatmap: return "heatmap";
    case DiffStyle::AbsDiff: return "abs";
  }
  return "heatmap";
}

std::optional<DiffStyle> parse_diff_style(const std::string& id) {
  if (id == "heatmap") return DiffStyle::Heatmap;
  if (id == "abs") return DiffStyle::AbsDiff;
  return std::nullopt;
}

std::string edge_style_id(EdgeStyle style) {
  switch (style) {
    case EdgeStyle::Overlay: return "overlay";
    case EdgeStyle::Diff: return "diff";
    case EdgeStyle::A: return "a";
    case EdgeStyle::B: return "b";
  }
  return "overlay";
}

std::optional<EdgeStyle> parse_edge_style(const std::string& id) {
  if (id == "overlay") return EdgeStyle::Overlay;
  if (id == "diff") return EdgeStyle::Diff;
  if (id == "a") return EdgeStyle::A;
  if (id == "b") return EdgeStyle::B;
  return std::nullopt;
}

int clamp_blink_interval_ms(int ms) {
  return std::clamp(ms, kBlinkIntervalMinMs, kBlinkIntervalMaxMs);
}

bool blink_shows_b(int elapsed_ms, int interval_ms) {
  const int step = clamp_blink_interval_ms(interval_ms);
  const int clamped_elapsed = std::max(0, elapsed_ms);
  return ((clamped_elapsed / step) % 2) == 1;
}

int swipe_split_column(int width, double ratio) {
  if (width <= 0) return 0;
  const double r = std::clamp(ratio, 0.0, 1.0);
  return std::clamp(static_cast<int>(std::lround(static_cast<double>(width) * r)), 0, width);
}

double swipe_ratio_from_x(double x, int width) {
  if (width <= 0) return 0.5;
  return std::clamp(x / static_cast<double>(width), 0.0, 1.0);
}

bool hit_test_swipe_divider(double x, int width, double ratio, double tolerance_px) {
  if (width <= 0) return false;
  const int split = swipe_split_column(width, ratio);
  return std::fabs(x - static_cast<double>(split)) <= std::max(0.0, tolerance_px);
}

double clamp_zoom(double zoom) { return std::min(kZoomMax, std::max(kZoomMin, zoom)); }

View fit_view(double vw, double vh, double iw, double ih) {
  if (iw <= 0 || ih <= 0 || vw <= 0 || vh <= 0) return View{1.0, 0.0, 0.0};
  const double zoom = clamp_zoom(std::min(vw / iw, vh / ih));
  return View{zoom, (vw - iw * zoom) / 2.0, (vh - ih * zoom) / 2.0};
}

View actual_view(double vw, double vh, double iw, double ih) {
  return View{1.0, (vw - iw) / 2.0, (vh - ih) / 2.0};
}

View zoom_at(View view, double factor, double cx, double cy) {
  const double zoom = clamp_zoom(view.zoom * factor);
  const double k = zoom / view.zoom;
  return View{zoom, cx - (cx - view.x) * k, cy - (cy - view.y) * k};
}

View pan_by(View view, double dx, double dy) {
  view.x += dx;
  view.y += dy;
  return view;
}

std::pair<int, int> screen_to_image(const View& view, double sx, double sy) {
  return {static_cast<int>(std::floor((sx - view.x) / view.zoom)),
          static_cast<int>(std::floor((sy - view.y) / view.zoom))};
}

double wheel_factor(double delta_y) { return std::exp(-std::min(200.0, std::max(-200.0, delta_y)) * 0.0015); }

std::optional<Px> pixel_at(const Img& img, double x, double y) {
  const int xi = static_cast<int>(std::floor(x));
  const int yi = static_cast<int>(std::floor(y));
  if (xi < 0 || yi < 0 || xi >= img.width || yi >= img.height) return std::nullopt;
  const std::size_t i = (static_cast<std::size_t>(yi) * img.width + xi) * 4;
  Px px;
  px.r = img.data[i];
  px.g = img.data[i + 1];
  px.b = img.data[i + 2];
  px.a = img.data[i + 3];
  px.hex = "#" + hex2(px.r) + hex2(px.g) + hex2(px.b);
  return px;
}

std::string pixel_text(const std::optional<Px>& px) {
  if (!px) return "outside";
  return std::to_string(px->r) + "," + std::to_string(px->g) + "," + std::to_string(px->b) + "," +
         std::to_string(px->a) + " " + px->hex;
}

std::optional<ChannelDiff> channel_diff(const std::optional<Px>& a, const std::optional<Px>& b) {
  if (!a || !b) return std::nullopt;
  return ChannelDiff{std::abs(a->r - b->r), std::abs(a->g - b->g), std::abs(a->b - b->b),
                     std::abs(a->a - b->a)};
}

const std::vector<std::string>& score_labels() {
  static const std::vector<std::string> labels = {"0 unusable", "1 poor", "2 acceptable", "3 good",
                                                  "4 excellent"};
  return labels;
}

std::string rating_note(const std::optional<InspectRef>& a, const std::string& mode,
                        const std::string& note) {
  std::string head = "Inspect pair, A=" + (a ? ref_text(*a) : "none") + " (rated image is B; " + mode + ")";
  // Web: note.trim() — both ends.
  const size_t first = note.find_first_not_of(" \t\r\n");
  const size_t last = note.find_last_not_of(" \t\r\n");
  const std::string tail = first == std::string::npos ? "" : note.substr(first, last - first + 1);
  std::string out = tail.empty() ? head : head + ". " + tail;
  if (out.size() > 2000) out.resize(2000);
  return out;
}

namespace {

bool is_valid_img(const Img& img) {
  return img.width > 0 && img.height > 0 &&
         img.data.size() >= static_cast<std::size_t>(img.width) * static_cast<std::size_t>(img.height) * 4;
}

Img align_b_to_a(const Img& a, const Img& b) {
  if (!is_valid_img(b)) return {};
  if (!is_valid_img(a) || same_size(a, b)) return b;
  return fit_to_size(b, a.width, a.height);
}

}  // namespace

Img compose_side_by_side(const Img& a, const Img& b) {
  if (!is_valid_img(a) && !is_valid_img(b)) return {};
  const int w = is_valid_img(a) ? a.width : b.width;
  const int h = is_valid_img(a) ? a.height : b.height;
  const Img b_fit = is_valid_img(a) ? align_b_to_a(a, b) : b;

  Img out;
  out.width = w * 2;
  out.height = h;
  out.data.assign(static_cast<std::size_t>(out.width) * static_cast<std::size_t>(h) * 4, 0);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const std::size_t src = (static_cast<std::size_t>(y) * w + x) * 4;
      const std::size_t dst_l = (static_cast<std::size_t>(y) * out.width + x) * 4;
      const std::size_t dst_r = (static_cast<std::size_t>(y) * out.width + (w + x)) * 4;
      if (is_valid_img(a)) {
        for (int c = 0; c < 4; ++c) out.data[dst_l + c] = a.data[src + c];
      } else {
        out.data[dst_l] = 18;
        out.data[dst_l + 1] = 18;
        out.data[dst_l + 2] = 22;
        out.data[dst_l + 3] = 255;
      }
      if (is_valid_img(b_fit)) {
        for (int c = 0; c < 4; ++c) out.data[dst_r + c] = b_fit.data[src + c];
      } else {
        out.data[dst_r] = 18;
        out.data[dst_r + 1] = 18;
        out.data[dst_r + 2] = 22;
        out.data[dst_r + 3] = 255;
      }
    }
  }
  return out;
}

Img compose_swipe(const Img& a, const Img& b, double ratio) {
  if (!is_valid_img(a) && !is_valid_img(b)) return {};
  const int w = is_valid_img(a) ? a.width : b.width;
  const int h = is_valid_img(a) ? a.height : b.height;
  const Img b_fit = is_valid_img(a) ? align_b_to_a(a, b) : b;
  const int split = swipe_split_column(w, ratio);

  Img out;
  out.width = w;
  out.height = h;
  out.data.assign(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4, 0);
  for (int y = 0; y < h; ++y) {
    for (int x = 0; x < w; ++x) {
      const std::size_t p = (static_cast<std::size_t>(y) * w + x) * 4;
      const Img* pick = (x < split) ? (is_valid_img(a) ? &a : nullptr) : (is_valid_img(b_fit) ? &b_fit : nullptr);
      if (pick) {
        for (int c = 0; c < 4; ++c) out.data[p + c] = pick->data[p + c];
      } else {
        out.data[p] = 18;
        out.data[p + 1] = 18;
        out.data[p + 2] = 22;
        out.data[p + 3] = 255;
      }
    }
  }
  return out;
}

Img compose_blink(const Img& a, const Img& b, bool show_b) {
  if (!is_valid_img(a) && !is_valid_img(b)) return {};
  if (show_b) {
    if (is_valid_img(b)) return is_valid_img(a) ? align_b_to_a(a, b) : b;
    return a;
  }
  if (is_valid_img(a)) return a;
  return b;
}

Img compose_diff(const Img& a, const Img& b, double gain, DiffStyle style, bool dim_underlay,
                 double underlay_alpha) {
  if (!is_valid_img(a) || !is_valid_img(b)) return {};
  const Img b_fit = align_b_to_a(a, b);
  if (style == DiffStyle::AbsDiff) {
    return diff_abs(a, b_fit, gain);
  }
  const Img heat = diff_heatmap(a, b_fit, gain);
  const int w = a.width;
  const int h = a.height;
  const double alpha = dim_underlay ? std::clamp(underlay_alpha, 0.0, 1.0) : 0.0;
  constexpr double kBgR = 18.0;
  constexpr double kBgG = 18.0;
  constexpr double kBgB = 22.0;

  Img out;
  out.width = w;
  out.height = h;
  out.data.resize(static_cast<std::size_t>(w) * static_cast<std::size_t>(h) * 4);
  const std::size_t n = static_cast<std::size_t>(w) * static_cast<std::size_t>(h);
  for (std::size_t i = 0; i < n; ++i) {
    const std::size_t p = i * 4;
    if (heat.data[p + 3] > 0) {
      out.data[p] = heat.data[p];
      out.data[p + 1] = heat.data[p + 1];
      out.data[p + 2] = heat.data[p + 2];
      out.data[p + 3] = 255;
    } else if (alpha > 0.0) {
      out.data[p] = static_cast<std::uint8_t>(std::lround(kBgR * (1.0 - alpha) + a.data[p] * alpha));
      out.data[p + 1] = static_cast<std::uint8_t>(std::lround(kBgG * (1.0 - alpha) + a.data[p + 1] * alpha));
      out.data[p + 2] = static_cast<std::uint8_t>(std::lround(kBgB * (1.0 - alpha) + a.data[p + 2] * alpha));
      out.data[p + 3] = 255;
    } else {
      out.data[p] = static_cast<std::uint8_t>(kBgR);
      out.data[p + 1] = static_cast<std::uint8_t>(kBgG);
      out.data[p + 2] = static_cast<std::uint8_t>(kBgB);
      out.data[p + 3] = 255;
    }
  }
  return out;
}

Img compose_edges(const Img& a, const Img& b, EdgeStyle style) {
  const bool has_a = is_valid_img(a);
  const bool has_b = is_valid_img(b);
  if (!has_a && !has_b) return {};

  if (style == EdgeStyle::A) return has_a ? sobel_edges(a) : Img{};
  if (style == EdgeStyle::B) {
    if (!has_b) return {};
    return sobel_edges(has_a ? align_b_to_a(a, b) : b);
  }
  if (!has_a) return sobel_edges(b);
  if (!has_b) return sobel_edges(a);

  const Img ea = sobel_edges(a);
  const Img eb = sobel_edges(align_b_to_a(a, b));
  if (style == EdgeStyle::Diff) return edge_diff(ea, eb);
  return edge_overlay(ea, eb);
}

}  // namespace rp::dashboard::inspect
