#include "screens/figure_lab/view3d/anatomy.hpp"

#include <algorithm>
#include <cmath>
#include <map>
#include <utility>
#include <vector>

namespace rp::dashboard::figure_lab {
namespace {
struct Point {
  double x, z;
};
struct Vertex {
  Point p;
  std::vector<int> neighbours;
  bool visited = false;
};
struct Loop {
  std::vector<Point> points;
  double left = 0, right = 0, front = 0, back = 0;
  double perimeter = 0, area = 0;

  void append(Point p) {
    if (points.empty()) {
      left = right = p.x;
      back = front = p.z;
    }
    left = std::min(left, p.x);
    right = std::max(right, p.x);
    front = std::max(front, p.z);
    back = std::min(back, p.z);
    points.push_back(p);
  }
  void finish() {
    Point a = points.back();
    for (Point b : points) {
      area += a.x * b.z - a.z * b.x;
      perimeter += std::hypot(b.x - a.x, b.z - a.z);
      a = b;
    }
    area = std::abs(area) * 0.5;
  }
};

double orientation(Point a, Point b, Point p) {
  return (b.x - a.x) * (p.z - a.z) - (b.z - a.z) * (p.x - a.x);
}

// A crossing between two independent meshes need not have a shared vertex.
// Sweep in X to limit intersection tests to overlapping edge boxes.
bool crossings(const std::vector<Loop>& loops, const Loop& body) {
  struct Edge {
    Point p, q;
    const Loop* loop;
    size_t index;
  };
  std::vector<Edge> edges;
  for (const auto& loop : loops) {
    if (loop.left > body.right || loop.right < body.left ||
        loop.front < body.back || loop.back > body.front) continue;
    for (size_t i = 0; i < loop.points.size(); ++i) {
      auto a = loop.points[i], b = loop.points[(i + 1) % loop.points.size()];
      if (a.x > b.x) std::swap(a, b);
      edges.push_back({a, b, &loop, i});
    }
  }
  std::sort(edges.begin(), edges.end(), [](const Edge& a, const Edge& b) { return a.p.x < b.p.x; });
  for (size_t i = 0; i < edges.size(); ++i) {
    const auto& a = edges[i];
    for (size_t j = i + 1; j < edges.size() && edges[j].p.x <= a.q.x; ++j) {
      const auto& b = edges[j];
      if (a.loop != &body && b.loop != &body) continue;
      if (a.loop == b.loop && ((a.index + 1) % body.points.size() == b.index ||
                               (b.index + 1) % body.points.size() == a.index)) continue;
      if (std::min(b.p.z, b.q.z) > std::max(a.p.z, a.q.z) ||
          std::max(b.p.z, b.q.z) < std::min(a.p.z, a.q.z)) continue;
      if (orientation(a.p, a.q, b.p) * orientation(a.p, a.q, b.q) <= 0 &&
          orientation(b.p, b.q, a.p) * orientation(b.p, b.q, a.q) <= 0) return true;
    }
  }
  return false;
}
}  // namespace

std::optional<Section> central_contour(const FigureSlice& slice, double units_to_mm,
                                       std::string& note) {
  note.clear();
  if (slice.empty() || !std::isfinite(units_to_mm) || units_to_mm <= 0) {
    note = "No scaled section";
    return {};
  }
  // Match triangle seams in 0.0001 mm bins. Use original doubles for the
  // dimensions, including every concavity in the perimeter.
  std::map<std::pair<long long, long long>, int> ids;
  std::vector<Vertex> vertices;
  const auto endpoint = [&](double x, double z) {
    Point p{x * units_to_mm, z * units_to_mm};
    if (!std::isfinite(p.x) || !std::isfinite(p.z) ||
        std::max(std::abs(p.x), std::abs(p.z)) > 1e7) return -1;
    const auto key = std::make_pair(std::llround(p.x * 10000), std::llround(p.z * 10000));
    const auto [it, fresh] = ids.emplace(key, static_cast<int>(vertices.size()));
    if (fresh) vertices.push_back({p, {}, false});
    return it->second;
  };
  for (const auto& seg : slice.segments) {
    const int a = endpoint(seg.x0, seg.z0), b = endpoint(seg.x1, seg.z1);
    if (a < 0 || b < 0) {
      note = "Invalid vertex";
      return {};
    }
    if (a == b) continue;
    const auto& neighbours = vertices[a].neighbours;
    if (std::find(neighbours.begin(), neighbours.end(), b) != neighbours.end()) continue;
    vertices[a].neighbours.push_back(b);
    vertices[b].neighbours.push_back(a);
  }

  // Some exporters split vertices at material and UV seams. Join only
  // mutually unique endpoint pairs that differ by at most 0.05 mm.
  std::vector<int> ends;
  for (int i = 0; i < static_cast<int>(vertices.size()); ++i)
    if (vertices[i].neighbours.size() == 1) ends.push_back(i);
  std::sort(ends.begin(), ends.end(), [&](int a, int b) { return vertices[a].p.x < vertices[b].p.x; });
  std::vector<int> partner(vertices.size(), -1);
  for (size_t i = 0; i < ends.size(); ++i) {
    const int a = ends[i];
    const Point p = vertices[a].p;
    for (size_t j = i + 1; j < ends.size(); ++j) {
      const int b = ends[j];
      const Point q = vertices[b].p;
      if (q.x - p.x > 0.05) break;
      if (vertices[a].neighbours.front() == b || std::hypot(q.x - p.x, q.z - p.z) > 0.05) continue;
      partner[a] = partner[a] == -1 ? b : -2;
      partner[b] = partner[b] == -1 ? a : -2;
    }
  }
  for (int a : ends) {
    const int b = partner[a];
    if (b >= 0 && partner[b] == a) vertices[a].neighbours.push_back(b);
  }
  // An unrelated open prop should not invalidate the torso. Keep the
  // component bounds and reject any that overlap the measured contour.
  std::vector<Loop> broken;
  for (int i = 0; i < static_cast<int>(vertices.size()); ++i) {
    if (vertices[i].visited || vertices[i].neighbours.empty() || vertices[i].neighbours.size() == 2)
      continue;
    Loop part;
    std::vector<int> work{i};
    while (!work.empty()) {
      auto& v = vertices[work.back()];
      work.pop_back();
      if (v.visited) continue;
      v.visited = true;
      part.append(v.p);
      for (int n : v.neighbours) if (!vertices[n].visited) work.push_back(n);
    }
    broken.push_back(std::move(part));
  }
  std::vector<Loop> loops;
  for (int i = 0; i < static_cast<int>(vertices.size()); ++i) {
    if (vertices[i].visited || vertices[i].neighbours.empty()) continue;
    Loop loop;
    int previous = -1, current = i;
    do {
      auto& v = vertices[current];
      if (v.visited || v.neighbours.size() != 2) {
        note = v.neighbours.size() < 2 ? "Open cut · incomplete mesh" :
                                        "Branched cut · possible arm collision";
        return {};
      }
      loop.append(v.p);
      v.visited = true;
      const int next = v.neighbours[v.neighbours[0] == previous ? 1 : 0];
      previous = current;
      current = next;
    } while (current != i);
    loop.finish();
    if (loop.points.size() > 2) loops.push_back(std::move(loop));
  }
  const Loop* body = nullptr;
  for (const auto& loop : loops) {
    if (loop.left >= 0 || loop.right <= 0) continue;
    if (!body || loop.area > body->area) body = &loop;
  }
  if (!body || body->area <= 0) {
    note = broken.empty() ? "No closed central body" : "Open cut · incomplete mesh";
    return {};
  }
  for (const auto& part : broken) {
    if (part.left > body->right || part.right < body->left ||
        part.front < body->back || part.back > body->front) continue;
    note = "Open or branched cut · check arm collision";
    return {};
  }
  if (crossings(loops, *body)) {
    note = "Intersecting contours · arm or prop collision";
    return {};
  }
  const double width = body->right - body->left;
  const double depth = body->front - body->back;
  // A single fused sleeve can still form a perfectly closed loop. A
  // perimeter longer than the enclosing rectangle proves the cut has
  // substantial indentations. Keep it out of the extremum search.
  if (width > 2.65 * depth || body->area < 0.46 * width * depth ||
      body->perimeter > 2 * (width + depth) + 0.5) {
    note = "Possible fused arm or prop · inspect cut";
    return {};
  }
  for (const auto& loop : loops) {
    if (&loop == body) continue;
    if (loop.left < 0 && loop.right > 0 &&
        (loop.back > body->front || loop.front < body->back) && loop.area > body->area * 0.5) {
      note = "Ambiguous central shells";
      return {};
    }
  }
  double seam = 0;
  for (int i : ends) {
    const auto& p = vertices[i].p;
    if (partner[i] < i || partner[partner[i]] != i || p.x < body->left || p.x > body->right ||
        p.z < body->back || p.z > body->front) continue;
    const auto& q = vertices[partner[i]].p;
    seam += std::hypot(p.x - q.x, p.z - q.z);
  }
  if (seam > 0.45) {
    note = "Open seams exceed tolerance";
    return {};
  }
  const bool isolated = loops.size() > 1 || !broken.empty();
  if (isolated) note = "Central contour · other shells excluded";
  if (seam > 0) {
    if (isolated) note += " · ";
    note += "Matched split seams";
  }
  return Section{width, depth, body->perimeter, isolated};
}
}  // namespace rp::dashboard::figure_lab
