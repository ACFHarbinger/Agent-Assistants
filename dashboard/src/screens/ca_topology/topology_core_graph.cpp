// Qt-free core of ca-topology: the constellation graph and its 3D scene.

#include "topology_core.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cmath>
#include <map>
#include <set>
#include <tuple>
#include "topology_core_detail.hpp"

namespace rp::dashboard::ca_topology {

using detail_topology_core::kPi;

namespace {

constexpr const char* kEmDash = "\xE2\x80\x94";      // —
constexpr const char* kArrow = "\xE2\x86\x92";       // →
constexpr const char* kAtLeast = "\xE2\x89\xA5 ";    // "≥ "
constexpr const char* kMiddleDot = " \xC2\xB7 ";     // " · "
constexpr const char* kLifetimeBucket = "lifetime (not windowed)";

// ------------------------------------------------------------------ graph helpers

template <typename Row>
const Row* latest(const std::vector<const Row*>& rows) {
  const Row* best = nullptr;
  int64_t best_at = 0;
  for (const Row* row : rows) {
    const int64_t at = parse_hub_time(row->created_at).value_or(0);
    if (!best || at > best_at) {
      best = row;
      best_at = at;
    }
  }
  return best;
}

// countFields: a count shown as a floor ("≥ n unit", estimated) when its list is partial.
void count_fields(Mark& mark, std::size_t count, const std::string& unit, bool floor) {
  mark.value = static_cast<double>(count);
  mark.unit = unit;
  if (floor) {
    mark.provenance = Provenance::kEstimated;
    mark.display = std::string(kAtLeast) + format_grouped(static_cast<int64_t>(count)) + " " + unit;
  } else {
    mark.provenance = Provenance::kMeasured;
  }
}

}  // namespace

// ==================================================================== graph

std::string provenance_name(Provenance provenance) {
  switch (provenance) {
    case Provenance::kMeasured: return "measured";
    case Provenance::kEstimated: return "estimated";
    case Provenance::kUnknown: return "unknown";
  }
  return "unknown";
}

Constellation build_constellation(const TopologyData& data, WindowPreset preset, int64_t now_ms,
                                  const Coverage& coverage) {
  Constellation graph;
  if (data.agents.empty()) return graph;
  const std::string window_label = hub_window_label(preset);
  std::set<std::string> ids;
  for (const Agent& a : data.agents) ids.insert(a.id);

  std::vector<const Message*> win_messages;
  std::vector<const Wake*> win_wakes;
  std::set<std::string> active_ids;
  for (const Message& m : data.messages) {
    if (!in_hub_window(m.created_at, preset, now_ms)) continue;
    win_messages.push_back(&m);
    active_ids.insert(m.from_agent);
    active_ids.insert(m.to_agent);
  }
  for (const Wake& w : data.wakes) {
    if (!in_hub_window(w.created_at, preset, now_ms)) continue;
    win_wakes.push_back(&w);
    active_ids.insert(w.target_agent);
  }

  GraphNode hub;
  hub.id = "hub";
  hub.label = "Hub";
  hub.role = "Shared Hub";
  hub.tier = 0;
  hub.tone = Tone::kOk;
  hub.metric = std::to_string(data.agents.size()) + " agents";
  hub.metric_label = "Roster";
  hub.mark.kind = "hub";
  hub.mark.id = "hub";
  hub.mark.label = "Agents";
  hub.mark.value = static_cast<double>(data.agents.size());
  hub.mark.unit = "agents";
  hub.mark.bucket = "current roster";
  hub.mark.provenance = Provenance::kMeasured;
  graph.nodes.push_back(hub);

  const bool partial = any_partial(coverage);
  const double count = static_cast<double>(std::max<std::size_t>(1, data.agents.size()));
  for (std::size_t idx = 0; idx < data.agents.size(); ++idx) {
    const Agent& agent = data.agents[idx];
    const Metric* metric = nullptr;
    for (const Metric& m : data.metrics)
      if (m.agent_id == agent.id) { metric = &m; break; }
    const Budget* budget = nullptr;
    for (const Budget& b : data.budgets)
      if (b.agent_id == agent.id) { budget = &b; break; }

    GraphNode node;
    node.id = agent.id;
    node.label = agent.display_name;
    node.tier = 1;
    node.angle = static_cast<double>(idx) * 360.0 / count;
    if (budget && budget->paused) {
      node.role = "Paused by budget";
      node.tone = Tone::kCrit;
    } else if (active_ids.count(agent.id)) {
      node.role = "Active (" + window_label + ")";
      node.tone = Tone::kCyan;
    } else if (partial) {
      node.role = "No loaded events (" + window_label + "; older rows not loaded)";
      node.tone = Tone::kUnknown;
    } else {
      node.role = "Quiet (" + window_label + ")";
      node.tone = Tone::kIdle;
    }
    node.metric = metric ? format_grouped(metric->provider_calls) + " calls" : kEmDash;
    node.metric_label = "Provider calls";
    node.data = {
        {"Lines written", metric ? format_grouped(metric->lines_written) : kEmDash},
        {"Tokens (est.)", metric ? format_grouped(metric->tokens_used) : kEmDash},
        {"Budget", budget ? js_number(budget->spent_units) + "/" + js_number(budget->limit_units)
                          : kEmDash},
    };
    node.mark.kind = "agent";
    node.mark.id = agent.id;
    node.mark.label = "Provider calls";
    if (metric) node.mark.value = static_cast<double>(metric->provider_calls);
    node.mark.unit = "calls";
    node.mark.bucket = kLifetimeBucket;
    node.mark.provenance = metric ? Provenance::kMeasured : Provenance::kUnknown;
    node.mark.agent_id = agent.id;
    node.mark.target_kind = "agent";
    node.mark.target_id = agent.id;
    graph.nodes.push_back(std::move(node));
  }

  // One edge per sender->recipient pair and type, in first-seen order; goal sends get
  // their own edge, not a message edge.
  std::vector<std::tuple<bool, std::string, std::string>> pair_keys;
  std::map<std::tuple<bool, std::string, std::string>, std::vector<const Message*>> pairs;
  for (const Message* m : win_messages) {
    if (m->from_agent == m->to_agent || !ids.count(m->from_agent) || !ids.count(m->to_agent)) continue;
    auto key = std::make_tuple(is_goal_message(*m), m->from_agent, m->to_agent);
    auto [it, inserted] = pairs.try_emplace(key);
    if (inserted) pair_keys.push_back(key);
    it->second.push_back(m);
  }
  for (const auto& key : pair_keys) {
    const auto& rows = pairs[key];
    const auto& [goal, from, to] = key;
    const Message* last = latest(rows);
    GraphEdge edge;
    edge.id = std::string(goal ? "goal" : "msg") + ":" + from + "->" + to;
    edge.source = from;
    edge.target = to;
    edge.label = std::string(goal ? "Goals " : "Messages ") + from + " " + kArrow + " " + to;
    edge.active = std::any_of(rows.begin(), rows.end(), [](const Message* r) { return r->status == "pending"; });
    edge.mark.kind = "message";
    edge.mark.id = edge.id;
    edge.mark.label = goal ? "Goals" : "Messages";
    count_fields(edge.mark, rows.size(), goal ? "goals" : "messages", coverage.messages_partial);
    edge.mark.bucket = window_label;
    edge.mark.agent_id = from;
    if (last && !last->id.empty()) {
      edge.mark.target_kind = "message";
      edge.mark.target_id = last->id;
    }
    graph.edges.push_back(std::move(edge));
  }

  // A wake-tagged send is both a kind=wake message row and a wake request, so it draws
  // a msg: and a wake: edge.
  std::vector<std::string> wake_targets;
  std::map<std::string, std::vector<const Wake*>> wakes_by_target;
  for (const Wake* w : win_wakes) {
    if (!ids.count(w->target_agent)) continue;
    auto [it, inserted] = wakes_by_target.try_emplace(w->target_agent);
    if (inserted) wake_targets.push_back(w->target_agent);
    it->second.push_back(w);
  }
  for (const std::string& to : wake_targets) {
    const auto& rows = wakes_by_target[to];
    const Wake* last = latest(rows);
    GraphEdge edge;
    edge.id = "wake:" + to;
    edge.source = "hub";
    edge.target = to;
    edge.label = std::string("Hub wakes ") + kArrow + " " + to;
    edge.active = std::any_of(rows.begin(), rows.end(), [](const Wake* r) { return r->status == "pending"; });
    edge.mark.kind = "wake";
    edge.mark.id = edge.id;
    edge.mark.label = "Wakes";
    count_fields(edge.mark, rows.size(), "wakes", coverage.wakes_partial);
    edge.mark.bucket = window_label;
    edge.mark.agent_id = to;
    if (last && !last->id.empty()) {
      edge.mark.target_kind = "wake";
      edge.mark.target_id = last->id;
    }
    graph.edges.push_back(std::move(edge));
  }
  return graph;
}

std::string format_grouped(int64_t value) {
  const bool negative = value < 0;
  // Through unsigned so INT64_MIN does not overflow.
  uint64_t magnitude = negative ? 0 - static_cast<uint64_t>(value) : static_cast<uint64_t>(value);
  std::string digits_text = std::to_string(magnitude);
  std::string out;
  const std::size_t n = digits_text.size();
  for (std::size_t i = 0; i < n; ++i) {
    if (i > 0 && (n - i) % 3 == 0) out.push_back(',');
    out.push_back(digits_text[i]);
  }
  return negative ? "-" + out : out;
}

std::string format_number(double value, int max_fraction_digits) {
  if (!std::isfinite(value)) return kEmDash;
  const double scale = std::pow(10.0, max_fraction_digits);
  const double rounded = std::round(std::fabs(value) * scale);  // half away from zero
  const auto whole = static_cast<int64_t>(std::floor(rounded / scale));
  auto frac = static_cast<int64_t>(rounded - static_cast<double>(whole) * scale);
  std::string out = format_grouped(whole);
  if (frac > 0) {
    std::string frac_text = std::to_string(frac);
    while (static_cast<int>(frac_text.size()) < max_fraction_digits) frac_text.insert(0, "0");
    while (!frac_text.empty() && frac_text.back() == '0') frac_text.pop_back();
    out += "." + frac_text;
  }
  return value < 0 && (whole != 0 || frac != 0) ? "-" + out : out;
}

std::string js_number(double value) {
  if (std::isnan(value)) return "NaN";
  if (std::isinf(value)) return value > 0 ? "Infinity" : "-Infinity";
  if (value == std::floor(value) && std::fabs(value) < 1e21) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.0f", value);
    return std::string(buf) == "-0" ? "0" : buf;
  }
  char buf[64];
  const auto result = std::to_chars(buf, buf + sizeof buf, value);
  return std::string(buf, result.ptr);
}

std::string format_mark_value(const Mark& mark) {
  if (!mark.value || !std::isfinite(*mark.value) || mark.provenance == Provenance::kUnknown) {
    return kEmDash;
  }
  if (!mark.display.empty()) return mark.display;
  const std::string num = format_number(*mark.value, 1);
  return mark.unit.empty() ? num : num + " " + mark.unit;
}

std::string mark_readout(const Mark& mark) {
  return mark.label + ": " + format_mark_value(mark) + kMiddleDot + mark.bucket + kMiddleDot +
         provenance_name(mark.provenance);
}

// ==================================================================== 3D scene

Scene collaboration_scene(const Constellation& graph) {
  Scene scene;
  std::size_t satellites = 0;
  for (const GraphNode& n : graph.nodes)
    if (n.tier != 0) ++satellites;
  std::map<std::string, Vec3> positions;
  for (std::size_t index = 0; index < graph.nodes.size(); ++index) {
    const GraphNode& node = graph.nodes[index];
    Vec3 position;
    if (node.tier != 0) {
      const double degrees = node.angle ? *node.angle
                                        : static_cast<double>(index) * 360.0 /
                                              static_cast<double>(std::max<std::size_t>(1, satellites));
      const double radians = degrees * kPi / 180.0;
      position = {std::cos(radians) * kRingRadius, 0.0, std::sin(radians) * kRingRadius};
    }
    positions[node.id] = position;
    ScenePoint point;
    point.id = node.id;
    point.label = node.label;
    point.position = position;
    point.radius = node.tier == 0 ? kHubRadius : kAgentRadius;
    point.tone = node.tone;
    point.hub = node.tier == 0;
    scene.nodes.push_back(std::move(point));
  }
  for (const GraphEdge& edge : graph.edges) {
    auto from = positions.find(edge.source);
    auto to = positions.find(edge.target);
    if (from == positions.end() || to == positions.end()) continue;
    scene.links.push_back({edge.id, edge.source, edge.target, from->second, to->second, edge.active});
  }
  return scene;
}

TopologyView build_view(const TopologyData& all, WindowPreset preset, int64_t now_ms,
                        const std::optional<std::string>& agent_filter) {
  TopologyView view;
  view.coverage = topology_coverage(all.messages, all.wakes, preset, now_ms);
  const TopologyData data = filter_topology_data(all, agent_filter, true);
  view.graph = build_constellation(data, preset, now_ms, view.coverage);
  view.scene = collaboration_scene(view.graph);
  view.empty_roster = all.agents.empty();
  view.subtitle = std::string("Agents, messages, goals, and Hub wakes") + kMiddleDot + hub_window_label(preset);
  if (const auto lists = partial_lists_label(view.coverage)) {
    view.subtitle += std::string(kMiddleDot) + "only the newest " + *lists + " are loaded";
  }
  for (const GraphNode& n : view.graph.nodes) view.marks.push_back(n.mark);
  for (const GraphEdge& e : view.graph.edges) view.marks.push_back(e.mark);
  return view;
}

const char* tone_hex(const ThemePalette& palette, Tone tone) {
  switch (tone) {
    case Tone::kOk: return palette.ok;
    case Tone::kWarn: return palette.warn;
    case Tone::kCrit: return palette.error;
    case Tone::kCyan: return palette.info;
    case Tone::kIdle:
    case Tone::kUnknown: return palette.text_muted;
  }
  return palette.text_muted;
}

const char* link_hex(const ThemePalette& palette, bool active) {
  return active ? palette.info : palette.text_muted;
}

}  // namespace rp::dashboard::ca_topology
