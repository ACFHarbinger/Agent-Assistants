#include "screens/research/graphs/research_graphs_core.hpp"
#include <algorithm>
#include <cctype>
#include <charconv>
#include <cmath>
#include <limits>
#include <set>
#include <system_error>
#include <utility>
#include "research_graphs_core_detail.hpp"



namespace rp::dashboard::research_graphs {
using namespace detail_research_graphs_core;


std::vector<NodeLayout> layout_workflow(const Workflow& wf, const LayoutParams& p) {
  const auto& nodes = wf.nodes();
  const size_t n = nodes.size();
  std::vector<NodeLayout> out(n);
  if (n == 0) return out;

  std::map<std::string, size_t> idx;
  for (size_t i = 0; i < n; ++i) idx[nodes[i].id] = i;

  std::vector<std::vector<size_t>> preds(n), succs(n);
  {
    std::set<std::pair<size_t, size_t>> seen;
    for (const auto& e : wf.edges()) {
      auto f = idx.find(e.from_node);
      auto t = idx.find(e.to_node);
      if (f == idx.end() || t == idx.end() || f->second == t->second) continue;
      if (!seen.insert({f->second, t->second}).second) continue;
      preds[t->second].push_back(f->second);
      succs[f->second].push_back(t->second);
    }
  }
  auto id_less = [&](size_t a, size_t b) { return natural_id_less(nodes[a].id, nodes[b].id); };

  // Layers: longest path in a Kahn order; a stuck queue (cycle) releases the
  // smallest remaining id, so back edges are ignored deterministically.
  std::vector<int> indeg(n), layer(n, 0);
  std::vector<bool> placed(n, false);
  for (size_t i = 0; i < n; ++i) indeg[i] = static_cast<int>(preds[i].size());
  std::set<size_t, decltype(id_less)> ready(id_less);
  for (size_t i = 0; i < n; ++i) {
    if (indeg[i] == 0) ready.insert(i);
  }
  size_t done = 0;
  while (done < n) {
    if (ready.empty()) {
      size_t pick = n;
      for (size_t i = 0; i < n; ++i) {
        if (!placed[i] && (pick == n || id_less(i, pick))) pick = i;
      }
      ready.insert(pick);
    }
    const size_t cur = *ready.begin();
    ready.erase(ready.begin());
    if (placed[cur]) continue;
    int l = 0;
    for (size_t pr : preds[cur]) {
      if (placed[pr]) l = std::max(l, layer[pr] + 1);
    }
    layer[cur] = l;
    placed[cur] = true;
    ++done;
    for (size_t s : succs[cur]) {
      if (!placed[s] && --indeg[s] <= 0) ready.insert(s);
    }
  }

  int max_layer = 0;
  for (size_t i = 0; i < n; ++i) max_layer = std::max(max_layer, layer[i]);
  std::vector<std::vector<size_t>> layers(static_cast<size_t>(max_layer) + 1);
  for (size_t i = 0; i < n; ++i) layers[static_cast<size_t>(layer[i])].push_back(i);
  for (auto& L : layers) std::sort(L.begin(), L.end(), id_less);

  std::vector<double> pos(n, 0);
  auto assign_rows = [&](std::vector<size_t>& L) {
    for (size_t r = 0; r < L.size(); ++r) pos[L[r]] = static_cast<double>(r);
  };
  for (auto& L : layers) assign_rows(L);

  // Barycentre sweeps: forward (by predecessors), backward (by successors),
  // forward again. Nodes without neighbours on that side keep their row.
  auto sweep = [&](bool forward) {
    const int count = static_cast<int>(layers.size());
    for (int k = forward ? 1 : count - 2; forward ? k < count : k >= 0; k += forward ? 1 : -1) {
      auto& L = layers[static_cast<size_t>(k)];
      std::vector<std::pair<double, size_t>> keyed;
      for (size_t v : L) {
        const auto& nb = forward ? preds[v] : succs[v];
        double sum = 0;
        int cnt = 0;
        for (size_t u : nb) {
          if (forward ? layer[u] < layer[v] : layer[u] > layer[v]) {
            sum += pos[u];
            ++cnt;
          }
        }
        keyed.push_back({cnt ? sum / cnt : pos[v], v});
      }
      std::stable_sort(keyed.begin(), keyed.end(), [&](const auto& a, const auto& b) {
        if (a.first != b.first) return a.first < b.first;
        return id_less(a.second, b.second);
      });
      for (size_t r = 0; r < keyed.size(); ++r) L[r] = keyed[r].second;
      assign_rows(L);
    }
  };
  sweep(true);
  sweep(false);
  sweep(true);

  // Coordinates: columns left to right, each column centred on the tallest.
  std::vector<double> heights(n);
  for (size_t i = 0; i < n; ++i) heights[i] = node_height(nodes[i], p, used_output_count(wf, nodes[i].id));
  std::vector<double> col_h(layers.size(), 0);
  for (size_t k = 0; k < layers.size(); ++k) {
    for (size_t r = 0; r < layers[k].size(); ++r) {
      col_h[k] += heights[layers[k][r]] + (r ? p.v_gap : 0);
    }
  }
  const double tallest = *std::max_element(col_h.begin(), col_h.end());
  for (size_t k = 0; k < layers.size(); ++k) {
    double y = (tallest - col_h[k]) / 2.0;
    for (size_t r = 0; r < layers[k].size(); ++r) {
      const size_t v = layers[k][r];
      NodeLayout& nl = out[v];
      nl.id = nodes[v].id;
      nl.layer = static_cast<int>(k);
      nl.row = static_cast<int>(r);
      nl.width = p.node_width;
      nl.height = heights[v];
      nl.x = static_cast<double>(k) * (p.node_width + p.h_gap);
      nl.y = std::round(y);
      y += nl.height + p.v_gap;
    }
  }
  return out;
}

// ---------------------------------------------------------------------------
// Diff
// ---------------------------------------------------------------------------
std::vector<InputChange> diff_inputs(const JsonValue& before, const JsonValue& after) {
  std::vector<InputChange> out;
  auto class_of = [](const JsonValue* nv) {
    if (!nv) return std::string();
    const auto* ct = nv->find("class_type");
    return ct && ct->is_string() ? ct->text : std::string();
  };
  auto inputs_of = [](const JsonValue* nv) -> const JsonValue* {
    if (!nv) return nullptr;
    const auto* in = nv->find("inputs");
    return in && in->is_object() ? in : nullptr;
  };
  for (const auto& [id, an] : after.members) {
    const JsonValue* bn = before.find(id);
    if (!bn) {
      out.push_back(InputChange{id, class_of(&an), "(node)", "", "added"});
      continue;
    }
    if (class_of(bn) != class_of(&an)) {
      out.push_back(InputChange{id, class_of(&an), "class_type", class_of(bn), class_of(&an)});
    }
    const JsonValue* bi = inputs_of(bn);
    const JsonValue* ai = inputs_of(&an);
    if (ai) {
      for (const auto& [name, av] : ai->members) {
        const JsonValue* bv = bi ? bi->find(name) : nullptr;
        if (!bv) {
          out.push_back(InputChange{id, class_of(&an), name, "", compact_json(av)});
        } else if (!json_equal(*bv, av)) {
          out.push_back(InputChange{id, class_of(&an), name, compact_json(*bv), compact_json(av)});
        }
      }
    }
    if (bi) {
      for (const auto& [name, bv] : bi->members) {
        if (!ai || !ai->find(name)) out.push_back(InputChange{id, class_of(&an), name, compact_json(bv), ""});
      }
    }
  }
  for (const auto& [id, bn] : before.members) {
    if (!after.find(id)) out.push_back(InputChange{id, class_of(&bn), "(node)", "present", "removed"});
  }
  return out;
}

std::vector<InputChange> diff_against_original(const Workflow& wf) {
  return diff_inputs(wf.original(), wf.document());
}

std::string format_change(const InputChange& c) {
  auto shorten = [](const std::string& s) { return s.size() > 60 ? s.substr(0, 57) + "..." : s; };
  std::string s = "node " + c.node_id;
  if (!c.class_type.empty()) s += " (" + c.class_type + ")";
  s += " " + c.input + ": " + (c.before.empty() ? "(absent)" : shorten(c.before)) + " -> " +
       (c.after.empty() ? "(absent)" : shorten(c.after));
  return s;
}

}  // namespace rp::dashboard::research_graphs
