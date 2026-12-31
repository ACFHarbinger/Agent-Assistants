#include "core/command_palette.hpp"

#include <algorithm>
#include <cctype>
#include <map>
#include <set>
#include <sstream>

#include "core/json/json_util.hpp"
#include "core/nav_desks.hpp"
#include "core/nav_registry.hpp"

namespace rp::dashboard {

namespace {

char to_lower_ascii(char ch) {
  return static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
}

std::string trim_copy(const std::string& s) {
  size_t start = 0;
  while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) ++start;
  size_t end = s.size();
  while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) --end;
  return s.substr(start, end - start);
}

std::string lower_copy(const std::string& s) {
  std::string out;
  out.reserve(s.size());
  for (char c : s) out.push_back(to_lower_ascii(c));
  return out;
}

bool is_word_separator(char ch) {
  return std::isspace(static_cast<unsigned char>(ch)) || ch == '-' || ch == '_' || ch == '/' ||
         ch == ':' || ch == '(' || ch == '[' || ch == '.' || ch == '+';
}

bool is_word_boundary(const std::string& text, size_t idx) {
  if (idx == 0) return true;
  const char prev = text[idx - 1];
  const char cur = text[idx];
  if (is_word_separator(prev)) return true;
  if (std::islower(static_cast<unsigned char>(prev)) &&
      std::isupper(static_cast<unsigned char>(cur))) {
    return true;
  }
  return false;
}

std::vector<std::string> split_tokens(const std::string& s) {
  std::vector<std::string> out;
  std::istringstream iss(s);
  std::string tok;
  while (iss >> tok) out.push_back(tok);
  return out;
}

int kind_priority(PaletteKind kind) {
  switch (kind) {
    case PaletteKind::ScreenAction: return 0;
    case PaletteKind::GlobalAction: return 1;
    case PaletteKind::ScreenJump: return 2;
    case PaletteKind::Entity: return 3;
  }
  return 4;
}

int kind_bonus(PaletteKind kind) {
  switch (kind) {
    case PaletteKind::ScreenAction: return 10;
    case PaletteKind::GlobalAction: return 5;
    case PaletteKind::ScreenJump: return 0;
    case PaletteKind::Entity: return 25;
  }
  return 0;
}

FuzzyMatchResult match_single_subsequence(const std::string& q_trimmed, const std::string& text) {
  FuzzyMatchResult res;
  if (q_trimmed.empty()) {
    res.matched = true;
    res.score = 0;
    return res;
  }
  const std::string q_low = lower_copy(q_trimmed);
  const std::string t_low = lower_copy(text);
  if (q_low.size() > t_low.size()) return res;

  // Prefer word-boundary / earliest strong alignment via simple DP over (qi, ti)
  // when inputs are small (palette labels are short strings < 256 chars).
  const size_t qn = q_low.size();
  const size_t tn = t_low.size();

  // First check fast subsequence existence.
  size_t check_q = 0;
  for (size_t ti = 0; ti < tn && check_q < qn; ++ti) {
    if (t_low[ti] == q_low[check_q]) ++check_q;
  }
  if (check_q < qn) return res;

  // Exact full match shortcut.
  if (q_low == t_low) {
    res.matched = true;
    res.score = 300 + static_cast<int>(qn) * 15;
    res.matched_indices.resize(qn);
    for (size_t i = 0; i < qn; ++i) res.matched_indices[i] = i;
    return res;
  }

  // Greedy-with-boundary lookahead: prefer contiguous match or word boundary.
  // For exact contiguous substring occurrence, compute its best position first.
  int best_score = -1000000;
  std::vector<size_t> best_indices;

  // Candidate 1: exact contiguous substring match (pick earliest boundary if multiple).
  size_t pos = t_low.find(q_low);
  while (pos != std::string::npos) {
    int sc = static_cast<int>(qn) * 22;
    if (pos == 0) sc += 65;
    else if (is_word_boundary(text, pos)) sc += 40;
    sc -= static_cast<int>(pos) * 2;
    sc -= static_cast<int>(tn - qn);
    if (sc > best_score) {
      best_score = sc;
      best_indices.resize(qn);
      for (size_t i = 0; i < qn; ++i) best_indices[i] = pos + i;
    }
    pos = t_low.find(q_low, pos + 1);
  }

  // Candidate 2: subsequence preferring word boundaries (e.g. "sw" -> "Stitch Workspace").
  std::vector<size_t> seq_indices;
  seq_indices.reserve(qn);
  size_t ti = 0;
  for (size_t qi = 0; qi < qn; ++qi) {
    size_t chosen = std::string::npos;
    // Prefer a boundary match if one exists that still allows remaining chars to match.
    for (size_t cand = ti; cand < tn; ++cand) {
      if (t_low[cand] != q_low[qi]) continue;
      if (chosen == std::string::npos) chosen = cand;
      const bool contiguous = !seq_indices.empty() && cand == seq_indices.back() + 1;
      if (contiguous || is_word_boundary(text, cand)) {
        // Verify remaining query chars can still match after `cand`.
        size_t rem_q = qi + 1;
        for (size_t k = cand + 1; k < tn && rem_q < qn; ++k) {
          if (t_low[k] == q_low[rem_q]) ++rem_q;
        }
        if (rem_q == qn) {
          chosen = cand;
          break;
        }
      }
    }
    if (chosen == std::string::npos) break;
    seq_indices.push_back(chosen);
    ti = chosen + 1;
  }

  if (seq_indices.size() == qn) {
    int sc = static_cast<int>(qn) * 10;
    for (size_t i = 0; i < qn; ++i) {
      const size_t idx = seq_indices[i];
      if (idx == 0) sc += 25;
      else if (is_word_boundary(text, idx)) sc += 22;
      if (i > 0 && idx == seq_indices[i - 1] + 1) {
        sc += 16;
      } else if (i > 0) {
        const size_t gap = idx - seq_indices[i - 1] - 1;
        sc -= std::min(15, static_cast<int>(gap));
      }
    }
    sc -= static_cast<int>(seq_indices.front());
    sc -= static_cast<int>(tn - qn) / 2;
    if (sc > best_score) {
      best_score = sc;
      best_indices = std::move(seq_indices);
    }
  }

  if (best_indices.size() == qn) {
    res.matched = true;
    res.score = best_score;
    res.matched_indices = std::move(best_indices);
  }
  return res;
}

}  // namespace

FuzzyMatchResult fuzzy_match(const std::string& query, const std::string& text) {
  const std::string q = trim_copy(query);
  if (q.empty()) {
    return FuzzyMatchResult{true, 0, {}};
  }
  auto direct = match_single_subsequence(q, text);
  if (direct.matched) return direct;

  // Multi-token fallback: every space-separated token must fuzzy-match somewhere in `text`.
  const auto tokens = split_tokens(q);
  if (tokens.size() <= 1) return direct;

  int total_score = 0;
  std::vector<size_t> all_indices;
  for (const auto& tok : tokens) {
    auto m = match_single_subsequence(tok, text);
    if (!m.matched) return FuzzyMatchResult{};
    total_score += m.score;
    all_indices.insert(all_indices.end(), m.matched_indices.begin(), m.matched_indices.end());
  }
  std::sort(all_indices.begin(), all_indices.end());
  all_indices.erase(std::unique(all_indices.begin(), all_indices.end()), all_indices.end());
  return FuzzyMatchResult{true, total_score - 10, std::move(all_indices)};
}

int palette_frecency_score(const PaletteUse& use, int now) {
  if (use.id.empty() || use.count <= 0) return 0;
  const int age = std::max(0, now - use.last_used);
  const int recency = std::max(0, 32 - age);
  return use.count * 8 + recency * 3;
}

namespace {

const PaletteUse* find_use(const PaletteUsage& usage, const std::string& id) {
  for (const auto& item : usage.items) {
    if (item.id == id) return &item;
  }
  return nullptr;
}

int usage_score_for(const PaletteUsage& usage, const std::string& id) {
  const PaletteUse* use = find_use(usage, id);
  return use ? palette_frecency_score(*use, usage.tick) : 0;
}

}  // namespace

void note_palette_use(PaletteUsage& usage, const std::string& id) {
  if (id.empty()) return;
  ++usage.tick;
  for (auto& item : usage.items) {
    if (item.id == id) {
      ++item.count;
      item.last_used = usage.tick;
      return;
    }
  }
  usage.items.push_back(PaletteUse{id, 1, usage.tick});
  constexpr size_t kMaxUses = 80;
  if (usage.items.size() <= kMaxUses) return;
  std::stable_sort(usage.items.begin(), usage.items.end(), [&](const PaletteUse& a, const PaletteUse& b) {
    const int sa = palette_frecency_score(a, usage.tick);
    const int sb = palette_frecency_score(b, usage.tick);
    if (sa != sb) return sa > sb;
    return a.last_used > b.last_used;
  });
  usage.items.resize(kMaxUses);
}

std::string format_palette_usage(const PaletteUsage& usage) {
  std::ostringstream out;
  out << "tick " << usage.tick << "\n";
  for (const auto& item : usage.items) {
    if (item.id.empty() || item.id.find('\t') != std::string::npos ||
        item.id.find('\n') != std::string::npos) {
      continue;
    }
    out << item.id << "\t" << item.count << "\t" << item.last_used << "\n";
  }
  return out.str();
}

PaletteUsage parse_palette_usage(const std::string& raw) {
  PaletteUsage usage;
  std::istringstream in(raw);
  std::string line;
  while (std::getline(in, line)) {
    if (line.empty()) continue;
    if (line.rfind("tick ", 0) == 0) {
      try {
        usage.tick = std::max(0, std::stoi(line.substr(5)));
      } catch (...) {
        usage.tick = 0;
      }
      continue;
    }
    const size_t a = line.find('\t');
    if (a == std::string::npos) continue;
    const size_t b = line.find('\t', a + 1);
    if (b == std::string::npos) continue;
    PaletteUse item;
    item.id = line.substr(0, a);
    if (item.id.empty()) continue;
    try {
      item.count = std::max(0, std::stoi(line.substr(a + 1, b - a - 1)));
      item.last_used = std::max(0, std::stoi(line.substr(b + 1)));
    } catch (...) {
      continue;
    }
    usage.items.push_back(std::move(item));
  }
  return usage;
}

std::vector<RankedPaletteEntry> filter_palette_entries(
    const std::vector<PaletteEntry>& entries,
    const std::string& query,
    const PaletteUsage& usage) {
  const std::string q = trim_copy(query);
  const bool ranked_by_use = !usage.items.empty();
  struct Indexed {
    RankedPaletteEntry ranked;
    size_t original_index = 0;
    int frecency = 0;
  };
  std::vector<Indexed> matches;
  matches.reserve(entries.size());

  if (q.empty()) {
    for (size_t i = 0; i < entries.size(); ++i) {
      const int frecency = usage_score_for(usage, entries[i].id);
      if (entries[i].kind == PaletteKind::Entity && frecency <= 0) continue;
      matches.push_back({RankedPaletteEntry{entries[i], frecency}, i, frecency});
    }
    std::stable_sort(matches.begin(), matches.end(), [ranked_by_use](const Indexed& a, const Indexed& b) {
      if (ranked_by_use && a.frecency != b.frecency) return a.frecency > b.frecency;
      const int pa = kind_priority(a.ranked.entry.kind);
      const int pb = kind_priority(b.ranked.entry.kind);
      if (pa != pb) return pa < pb;
      return a.original_index < b.original_index;
    });
  } else {
    for (size_t i = 0; i < entries.size(); ++i) {
      const auto& e = entries[i];
      int best = -1000000;
      bool matched = false;

      if (auto m = fuzzy_match(q, e.label); m.matched) {
        matched = true;
        best = std::max(best, m.score + 40);
      }
      if (!e.category.empty()) {
        const std::string cat_label = e.category + " " + e.label;
        if (auto m = fuzzy_match(q, cat_label); m.matched) {
          matched = true;
          best = std::max(best, m.score + 15);
        }
      }
      const std::string combined =
          e.label + " " + e.category + " " + e.keywords + " " + e.screen_id + " " + e.shortcut +
          " " + e.target;
      if (auto m = fuzzy_match(q, combined); m.matched) {
        matched = true;
        best = std::max(best, m.score);
      }

      if (matched) {
        const int frecency = usage_score_for(usage, e.id);
        const int bonus = ranked_by_use ? std::min(40, frecency) : 0;
        matches.push_back({RankedPaletteEntry{e, best + kind_bonus(e.kind) + bonus}, i, frecency});
      }
    }

    std::stable_sort(matches.begin(), matches.end(), [](const Indexed& a, const Indexed& b) {
      if (a.ranked.score != b.ranked.score) return a.ranked.score > b.ranked.score;
      const int pa = kind_priority(a.ranked.entry.kind);
      const int pb = kind_priority(b.ranked.entry.kind);
      if (pa != pb) return pa < pb;
      return a.original_index < b.original_index;
    });
  }

  std::vector<RankedPaletteEntry> out;
  out.reserve(matches.size());
  for (auto& m : matches) out.push_back(std::move(m.ranked));
  return out;
}

std::vector<ShortcutHint> default_global_shortcuts() {
  // Keep this aligned with the QShortcut bindings in MainWindow::build_ui.
  return {
      {"Ctrl+K", "Open command palette (jump to any screen or run a command)", "Global"},
      {"Ctrl+,", "Open Application Settings", "Global"},
      {"F1", "Show keyboard shortcuts for the active screen and global controls", "Global"},
      {"F5 / Ctrl+R", "Refresh the active screen", "Global"},
      {"Ctrl+L", "Focus the left sidebar screen filter", "Global"},
      {"Ctrl+B", "Toggle left navigation sidebar", "Global"},
      {"Alt+Left", "Go back in screen navigation history", "Global"},
      {"Alt+Right", "Go forward in screen navigation history", "Global"},
      {"Ctrl+[ / Ctrl+]", "Cycle to previous or next screen", "Global"},
      {"Ctrl+= / Ctrl+- / Ctrl+0", "Increase, decrease, or reset font size", "Global"},
      {"Esc", "Clear nav filter, dismiss toast, collapse task tray, or close dialog", "Global"},
  };
}

std::vector<ShortcutGroup> build_shortcut_groups(
    const std::string& active_screen_label,
    const std::vector<ShortcutHint>& screen_shortcuts,
    const std::vector<ShortcutHint>& global_shortcuts) {
  std::vector<ShortcutGroup> groups;

  if (!screen_shortcuts.empty()) {
    const std::string base = active_screen_label.empty() ? "Active Screen" : active_screen_label;
    std::vector<std::string> cat_order;
    std::map<std::string, std::vector<ShortcutHint>> by_cat;
    for (const auto& hint : screen_shortcuts) {
      const std::string key = hint.category.empty() ? base : (base + " — " + hint.category);
      if (!by_cat.count(key)) {
        cat_order.push_back(key);
      }
      by_cat[key].push_back(hint);
    }
    for (const auto& title : cat_order) {
      groups.push_back(ShortcutGroup{title, std::move(by_cat[title])});
    }
  }

  if (!global_shortcuts.empty()) {
    groups.push_back(ShortcutGroup{"Global", global_shortcuts});
  }

  return groups;
}

std::vector<ShortcutGroup> filter_shortcut_groups(
    const std::vector<ShortcutGroup>& groups,
    const std::string& query) {
  const std::string q = trim_copy(query);
  if (q.empty()) return groups;

  const auto tokens = split_tokens(lower_copy(q));
  auto all_tokens_in = [&](const std::string& text) {
    const std::string hay = lower_copy(text);
    for (const auto& tok : tokens) {
      if (hay.find(tok) == std::string::npos) return false;
    }
    return true;
  };

  std::vector<ShortcutGroup> out;
  for (const auto& g : groups) {
    ShortcutGroup kept;
    kept.title = g.title;
    const bool group_matches = all_tokens_in(g.title);
    for (const auto& item : g.items) {
      const std::string hay =
          item.keys + " " + item.description + " " + item.category + " " + g.title;
      if (group_matches || all_tokens_in(hay)) {
        kept.items.push_back(item);
      }
    }
    if (!kept.items.empty()) {
      out.push_back(std::move(kept));
    }
  }
  return out;
}

namespace {

const json_util::JsonArray* json_named_array(const json_util::JsonValue& root, const char* key) {
  if (root.is_array()) return root.as_array();
  if (const auto* value = root.find(key); value && value->is_array()) return value->as_array();
  return nullptr;
}

std::string json_field(const json_util::JsonValue& item, const char* key) {
  if (const auto* value = item.find(key); value && value->is_string()) return value->as_string();
  return {};
}

}  // namespace

std::vector<PaletteEntry> palette_run_entries(const std::string& runs_json) {
  std::vector<PaletteEntry> out;
  json_util::JsonValue root;
  if (!json_util::json_parse(runs_json, root)) return out;
  const auto* runs = json_named_array(root, "runs");
  if (!runs) return out;
  for (const auto& item : *runs) {
    if (!item.is_object()) continue;
    const std::string name = json_field(item, "name");
    if (name.empty()) continue;
    PaletteEntry e;
    e.id = "run." + name;
    e.label = name;
    e.category = "Runs";
    e.keywords = "run " + name;
    e.kind = PaletteKind::Entity;
    e.screen_id = "research";
    e.target = name;
    out.push_back(std::move(e));
  }
  return out;
}

std::vector<PaletteEntry> palette_set_entries(const std::string& sets_json) {
  std::vector<PaletteEntry> out;
  json_util::JsonValue root;
  if (!json_util::json_parse(sets_json, root)) return out;
  const auto* sets = json_named_array(root, "sets");
  if (!sets) return out;
  for (const auto& item : *sets) {
    if (!item.is_object()) continue;
    const std::string id = json_field(item, "id");
    if (id.empty()) continue;
    const std::string name = json_field(item, "name");
    PaletteEntry e;
    e.id = "set." + id;
    e.label = name.empty() ? id : name;
    e.category = "Sets";
    e.keywords = "set " + id + " " + name;
    e.kind = PaletteKind::Entity;
    e.screen_id = "curate";
    e.target = id;
    out.push_back(std::move(e));
  }
  return out;
}

std::vector<PaletteEntry> palette_task_entries(const std::string& tasks_json) {
  std::vector<PaletteEntry> out;
  json_util::JsonValue root;
  if (!json_util::json_parse(tasks_json, root)) return out;
  const auto* tasks = json_named_array(root, "tasks");
  if (!tasks) return out;
  for (const auto& item : *tasks) {
    if (!item.is_object()) continue;
    const std::string id = json_field(item, "id");
    if (id.empty()) continue;
    const std::string title = json_field(item, "title");
    PaletteEntry e;
    e.id = "task." + id;
    e.label = title.empty() ? id : title;
    e.category = "Tasks";
    e.keywords = "task " + id + " " + title + " " + json_field(item, "description");
    e.kind = PaletteKind::Entity;
    e.screen_id = "tasks";
    e.target = id;
    out.push_back(std::move(e));
  }
  return out;
}

namespace {

std::string screen_label_for(const std::string& screen_id,
                             const std::map<std::string, std::string>& screen_labels) {
  if (auto it = screen_labels.find(screen_id); it != screen_labels.end() && !it->second.empty()) {
    return it->second;
  }
  for (const auto& d : default_screen_descriptors()) {
    if (d.id == screen_id) return d.label.empty() ? screen_id : d.label;
  }
  return screen_id;
}

bool screen_takes_run(const std::string& screen_id) {
  return screen_id == "research" || screen_id == "report_card" || screen_id == "stage-cursor";
}

bool screen_takes_set(const std::string& screen_id) {
  return screen_id == "curate" || screen_id == "dataset";
}

}  // namespace

void palette_carry_route_params(PaletteEntry& entry,
                                const std::map<std::string, std::string>& current_params) {
  if (auto it = current_params.find("run");
      it != current_params.end() && !it->second.empty() && screen_takes_run(entry.screen_id)) {
    entry.params["run"] = it->second;
  }
  if (auto it = current_params.find("set");
      it != current_params.end() && !it->second.empty() && screen_takes_set(entry.screen_id)) {
    entry.params["set"] = it->second;
  }
  if (auto it = current_params.find("open");
      it != current_params.end() && !it->second.empty() && entry.screen_id == "tasks") {
    entry.params["open"] = it->second;
  }
}

namespace {

void carry_route_params(PaletteEntry& entry, const std::map<std::string, std::string>& current_params) {
  palette_carry_route_params(entry, current_params);
}

void push_context_jump(std::vector<PaletteEntry>& out,
                       std::set<std::string>& seen,
                       const std::string& current_screen_id,
                       const std::string& dest_id,
                       const std::string& current_label,
                       const std::map<std::string, std::string>& current_params,
                       const std::map<std::string, std::string>& screen_labels,
                       const std::string& label_prefix) {
  if (dest_id.empty() || dest_id == current_screen_id || !seen.insert(dest_id).second) return;
  PaletteEntry e;
  e.id = "context." + current_screen_id + "." + dest_id;
  e.label = label_prefix + screen_label_for(dest_id, screen_labels);
  e.category = "This screen";
  e.keywords = current_screen_id + " " + dest_id + " " + current_label + " context destination";
  e.kind = PaletteKind::ScreenJump;
  e.screen_id = dest_id;
  carry_route_params(e, current_params);
  out.push_back(std::move(e));
}

}  // namespace

std::vector<PaletteEntry> palette_context_destinations(
    const std::string& current_screen_id,
    const std::map<std::string, std::string>& current_params,
    const std::map<std::string, std::string>& screen_labels) {
  std::vector<PaletteEntry> out;
  if (current_screen_id.empty()) return out;
  const std::string current_label = screen_label_for(current_screen_id, screen_labels);
  std::set<std::string> seen;
  seen.insert(current_screen_id);

  bool on_desk = false;
  for (const NavDesk& desk : nav_desks()) {
    bool lists_current = false;
    for (const auto& id : desk.screens) {
      if (id == current_screen_id) lists_current = true;
    }
    if (!lists_current) continue;
    on_desk = true;
    for (const auto& dest : desk.screens) {
      push_context_jump(out, seen, current_screen_id, dest, current_label, current_params,
                        screen_labels, "From " + current_label + ": Go to ");
    }
  }

  bool pinned_current = false;
  for (const auto& id : pinned_screens()) {
    if (id == current_screen_id) pinned_current = true;
  }
  if (pinned_current || !on_desk) {
    for (const auto& dest : pinned_screens()) {
      push_context_jump(out, seen, current_screen_id, dest, current_label, current_params,
                        screen_labels, "From " + current_label + ": Go to ");
    }
  }

  if (auto it = current_params.find("run"); it != current_params.end() && !it->second.empty()) {
    for (const char* dest : {"research", "report_card", "stage-cursor"}) {
      push_context_jump(out, seen, current_screen_id, dest, current_label, current_params,
                        screen_labels, "Open this run in ");
    }
  }
  if (auto it = current_params.find("set"); it != current_params.end() && !it->second.empty()) {
    for (const char* dest : {"curate", "dataset"}) {
      push_context_jump(out, seen, current_screen_id, dest, current_label, current_params,
                        screen_labels, "Open this set in ");
    }
  }
  if (auto it = current_params.find("open");
      it != current_params.end() && !it->second.empty() && current_screen_id != "tasks") {
    push_context_jump(out, seen, current_screen_id, "tasks", current_label, current_params,
                      screen_labels, "Open this task in ");
  }
  return out;
}

}  // namespace rp::dashboard
