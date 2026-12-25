#include "screens/figure_lab/view3d/figure_stations.hpp"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace rp::dashboard::figure_lab {

namespace {

struct Sample {
  double at = 0;
  double width = 0;
  double depth = 0;
};

std::vector<Sample> scan(const FigureMesh& figure, double lo, double hi, int steps) {
  std::vector<Sample> out;
  if (figure.height <= 0 || steps < 2) return out;
  for (int i = 0; i < steps; ++i) {
    const double at = lo + (hi - lo) * i / (steps - 1);
    const FigureSlice s = slice_figure(figure, at * figure.height, figure.height);
    if (s.empty()) continue;
    Sample row;
    row.at = at;
    row.width = s.has_body() ? s.body_width() : s.width();
    row.depth = s.has_body() ? s.body_depth() : s.depth();
    if (row.width > 0 && row.depth > 0) out.push_back(row);
  }
  return out;
}

}  // namespace

MeshStations derive_stations(const FigureMesh& figure) {
  MeshStations st;
  const auto bust_band = scan(figure, 0.66, 0.78, 13);
  const auto waist_band = scan(figure, 0.55, 0.68, 14);
  const auto hip_band = scan(figure, 0.45, 0.58, 14);

  auto best_depth = [](const std::vector<Sample>& rows) -> const Sample* {
    const Sample* best = nullptr;
    for (const Sample& s : rows) {
      if (!best || s.depth > best->depth) best = &s;
    }
    return best;
  };
  auto best_width = [](const std::vector<Sample>& rows, bool largest) -> const Sample* {
    const Sample* best = nullptr;
    for (const Sample& s : rows) {
      if (!best || (largest ? s.width > best->width : s.width < best->width)) best = &s;
    }
    return best;
  };

  if (const Sample* b = best_depth(bust_band)) {
    st.band_at[0] = b->at;
    st.found[0] = true;
  }
  if (const Sample* w = best_width(waist_band, false)) {
    st.band_at[1] = w->at;
    st.found[1] = true;
  }
  const double waist_at = st.found[1] ? st.band_at[1] : 0.62;
  std::vector<Sample> hips_below;
  for (const Sample& s : hip_band) {
    if (s.at < waist_at) hips_below.push_back(s);
  }
  if (const Sample* h = best_width(hips_below.empty() ? hip_band : hips_below, true)) {
    st.band_at[2] = h->at;
    st.found[2] = true;
  }
  if (st.found[0] || st.found[1] || st.found[2]) st.source = "derived";
  // Keep bust > waist > hips.
  if (st.band_at[0] <= st.band_at[1]) st.band_at[0] = std::min(0.95, st.band_at[1] + 0.04);
  if (st.band_at[1] <= st.band_at[2]) st.band_at[1] = std::min(0.90, st.band_at[2] + 0.04);
  return st;
}

std::optional<double> figure_facing_shoulders_hips(const FigureMesh& figure, double reference_height) {
  std::optional<double> best;
  double best_elongation = 0;
  for (double at : {0.50, 0.52, 0.54, 0.70, 0.74, 0.78}) {
    const FigureSlice s = slice_figure(figure, at * figure.height, reference_height);
    if (s.facing_deg && s.elongation > best_elongation) {
      best = s.facing_deg;
      best_elongation = s.elongation;
    }
  }
  return best;
}

double slice_perimeter(const FigureSlice& slice) {
  if (slice.segments.empty()) return 0;
  // Chain segments by matching endpoints. The longest loop is the outer perimeter.
  const double eps = 1e-5 * std::max(1.0, slice.width() + slice.depth());
  struct Node {
    double x, z;
  };
  std::vector<Node> nodes;
  auto find_or_add = [&](double x, double z) {
    for (std::size_t i = 0; i < nodes.size(); ++i) {
      if (std::hypot(nodes[i].x - x, nodes[i].z - z) <= eps) return static_cast<int>(i);
    }
    nodes.push_back({x, z});
    return static_cast<int>(nodes.size() - 1);
  };
  std::vector<std::pair<int, int>> edges;
  std::vector<double> lengths;
  for (const SliceSegment& seg : slice.segments) {
    const int a = find_or_add(seg.x0, seg.z0);
    const int b = find_or_add(seg.x1, seg.z1);
    if (a == b) continue;
    edges.emplace_back(a, b);
    lengths.push_back(std::hypot(seg.x1 - seg.x0, seg.z1 - seg.z0));
  }
  if (edges.empty()) return 0;

  std::vector<std::vector<int>> adj(nodes.size());
  for (int i = 0; i < static_cast<int>(edges.size()); ++i) {
    adj[static_cast<std::size_t>(edges[static_cast<std::size_t>(i)].first)].push_back(i);
    adj[static_cast<std::size_t>(edges[static_cast<std::size_t>(i)].second)].push_back(i);
  }

  std::vector<char> used(edges.size(), 0);
  double best = 0;
  for (int start = 0; start < static_cast<int>(edges.size()); ++start) {
    if (used[static_cast<std::size_t>(start)]) continue;
    double loop = 0;
    int edge = start;
    int node = edges[static_cast<std::size_t>(start)].first;
    int guard = 0;
    while (edge >= 0 && guard++ < static_cast<int>(edges.size()) + 2) {
      used[static_cast<std::size_t>(edge)] = 1;
      loop += lengths[static_cast<std::size_t>(edge)];
      const auto& e = edges[static_cast<std::size_t>(edge)];
      node = (e.first == node) ? e.second : e.first;
      int next = -1;
      for (int cand : adj[static_cast<std::size_t>(node)]) {
        if (!used[static_cast<std::size_t>(cand)]) {
          next = cand;
          break;
        }
      }
      edge = next;
    }
    best = std::max(best, loop);
  }
  if (best <= 0) {
    for (double len : lengths) best += len;
  }
  return best;
}

std::optional<double> measure_head_height(const FigureMesh& figure) {
  if (figure.height <= 0) return std::nullopt;
  double best_at = 0;
  double best_w = 0;
  bool found = false;
  for (int i = 0; i < 13; ++i) {
    const double at = 0.80 + 0.12 * i / 12.0;
    const FigureSlice s = slice_figure(figure, at * figure.height, figure.height);
    if (s.empty()) continue;
    const double w = s.has_body() ? s.body_width() : s.width();
    if (w <= 0) continue;
    if (!found || w < best_w) {
      best_w = w;
      best_at = at;
      found = true;
    }
  }
  if (!found || best_at <= 0 || best_at >= 1) return std::nullopt;
  return figure.height * (1.0 - best_at);
}

}  // namespace rp::dashboard::figure_lab
