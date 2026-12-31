#include "report_model.hpp"

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <sstream>
#include <utility>

namespace rp::dashboard::report {

namespace {

std::string to_upper_ascii(std::string s) {
  for (char& ch : s) {
    ch = static_cast<char>(std::toupper(static_cast<unsigned char>(ch)));
  }
  return s;
}

std::string trim_ascii(const std::string& s) {
  std::size_t start = 0;
  while (start < s.size() && std::isspace(static_cast<unsigned char>(s[start]))) {
    ++start;
  }
  std::size_t end = s.size();
  while (end > start && std::isspace(static_cast<unsigned char>(s[end - 1]))) {
    --end;
  }
  return s.substr(start, end - start);
}

std::vector<std::string> split_lines(const std::string& text) {
  std::vector<std::string> lines;
  std::size_t start = 0;
  while (start <= text.size()) {
    const std::size_t nl = text.find('\n', start);
    if (nl == std::string::npos) {
      if (start < text.size()) {
        std::string line = text.substr(start);
        if (!line.empty() && line.back() == '\r') line.pop_back();
        lines.push_back(std::move(line));
      }
      break;
    }
    std::string line = text.substr(start, nl - start);
    if (!line.empty() && line.back() == '\r') line.pop_back();
    lines.push_back(std::move(line));
    start = nl + 1;
    if (start == text.size()) break;
  }
  return lines;
}

struct DiffOp {
  char tag;  // ' ', '-', '+'
  std::string line;
  int left_line;   // 1-based line number in left, or 0
  int right_line;  // 1-based line number in right, or 0
};

std::vector<DiffOp> lcs_diff_ops(const std::vector<std::string>& a,
                                 const std::vector<std::string>& b) {
  const std::size_t n = a.size();
  const std::size_t m = b.size();
  std::vector<std::size_t> dp((n + 1) * (m + 1), 0);
  const auto at = [m](std::size_t i, std::size_t j) -> std::size_t {
    return i * (m + 1) + j;
  };
  for (std::size_t i = n; i-- > 0;) {
    for (std::size_t j = m; j-- > 0;) {
      if (a[i] == b[j]) {
        dp[at(i, j)] = 1 + dp[at(i + 1, j + 1)];
      } else {
        dp[at(i, j)] = std::max(dp[at(i + 1, j)], dp[at(i, j + 1)]);
      }
    }
  }

  std::vector<DiffOp> ops;
  ops.reserve(n + m);
  std::size_t i = 0;
  std::size_t j = 0;
  while (i < n && j < m) {
    if (a[i] == b[j]) {
      ops.push_back({' ', a[i], static_cast<int>(i + 1), static_cast<int>(j + 1)});
      ++i;
      ++j;
    } else if (dp[at(i + 1, j)] >= dp[at(i, j + 1)]) {
      ops.push_back({'-', a[i], static_cast<int>(i + 1), 0});
      ++i;
    } else {
      ops.push_back({'+', b[j], 0, static_cast<int>(j + 1)});
      ++j;
    }
  }
  while (i < n) {
    ops.push_back({'-', a[i], static_cast<int>(i + 1), 0});
    ++i;
  }
  while (j < m) {
    ops.push_back({'+', b[j], 0, static_cast<int>(j + 1)});
    ++j;
  }
  return ops;
}

std::string basename_of(const std::string& path) {
  const std::size_t slash = path.find_last_of("/\\");
  return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string first_string_of(const json_lite::Value& obj,
                            std::initializer_list<const char*> keys) {
  for (const char* k : keys) {
    const std::string v = obj.string_or(k);
    if (!v.empty()) return v;
  }
  return {};
}

int first_diff_line(const std::string& orig, const std::string& mut) {
  const auto a = split_lines(orig);
  const auto b = split_lines(mut);
  const std::size_t n = std::min(a.size(), b.size());
  for (std::size_t i = 0; i < n; ++i) {
    if (a[i] != b[i]) return static_cast<int>(i + 1);
  }
  return a.size() != b.size() ? static_cast<int>(n + 1) : 1;
}

bool parse_one_mutant_object(const json_lite::Value& obj,
                             int ordinal,
                             bool& skipped_non_survivor,
                             MutantChallenge& out) {
  skipped_non_survivor = false;
  if (!obj.is_object()) return false;

  const std::string status = to_upper_ascii(
      first_string_of(obj, {"status", "outcome", "verdict"}));
  if (!status.empty() && status != "SURVIVED") {
    skipped_non_survivor = true;
    return true;
  }

  MutantChallenge m;
  m.id = first_string_of(obj, {"id", "mutant_id"});
  if (m.id.empty()) {
    m.id = "mut-" + std::to_string(ordinal);
  }
  m.file_path = first_string_of(obj, {"file_path", "file", "path", "module"});
  m.module_name = first_string_of(obj, {"module_name"});
  if (m.module_name.empty() && !m.file_path.empty()) {
    m.module_name = basename_of(m.file_path);
  }
  if (m.module_name.empty()) {
    m.module_name = "target_module.py";
  }
  if (m.file_path.empty()) {
    m.file_path = m.module_name;
  }
  m.function_name = first_string_of(obj, {"function_name", "function", "symbol"});
  m.kind = first_string_of(obj, {"kind", "mutation_kind", "operator", "mutator"});
  if (m.kind.empty()) m.kind = "mutation";
  m.title = first_string_of(obj, {"title", "name", "description"});
  if (m.title.empty()) {
    m.title = m.function_name.empty() ? (m.module_name + " (" + m.kind + ")")
                                      : (m.function_name + " (" + m.kind + ")");
  }

  m.original_source = first_string_of(obj, {"original_source", "original", "source"});
  m.mutant_source = first_string_of(obj, {"mutant_source", "mutated_source", "mutant"});
  const std::string old_snip = obj.string_or("old");
  const std::string new_snip = obj.string_or("new");
  if (m.mutant_source.empty() && !m.original_source.empty() && !old_snip.empty()) {
    const std::size_t pos = m.original_source.find(old_snip);
    if (pos != std::string::npos && m.original_source.find(old_snip, pos + 1) == std::string::npos) {
      m.mutant_source = m.original_source;
      m.mutant_source.replace(pos, old_snip.size(), new_snip);
    }
  }

  m.unified_diff = first_string_of(obj, {"unified_diff", "diff"});
  if (m.unified_diff.empty()) {
    if (!m.original_source.empty() && !m.mutant_source.empty()) {
      m.unified_diff = compute_unified_diff("a/" + m.file_path, m.original_source,
                                            "b/" + m.file_path + " (mutant)", m.mutant_source);
    } else if (!old_snip.empty() || !new_snip.empty()) {
      m.unified_diff = compute_unified_diff("a/" + m.file_path, old_snip,
                                            "b/" + m.file_path + " (mutant)", new_snip);
    }
  }

  const int64_t ln = obj.int_or("line", obj.int_or("line_number", 0));
  if (ln > 0) {
    m.line_number = static_cast<int>(ln);
  } else if (!m.original_source.empty() && !m.mutant_source.empty()) {
    m.line_number = first_diff_line(m.original_source, m.mutant_source);
  }

  m.status = "SURVIVED";
  m.runnable = !m.original_source.empty() && !m.mutant_source.empty();

  // Reject completely empty placeholder records with no source and no diff.
  if (!m.runnable && m.unified_diff.empty()) {
    return false;
  }

  out = std::move(m);
  return true;
}

}  // namespace

std::string money(int64_t cents) {
  const int64_t abs_c = cents < 0 ? -cents : cents;
  char buf[40];
  std::snprintf(buf, sizeof(buf), "%s$%lld.%02lld", cents < 0 ? "-" : "",
                static_cast<long long>(abs_c / 100), static_cast<long long>(abs_c % 100));
  return buf;
}

std::string format_win_rate(const std::optional<double>& rate) {
  if (!rate.has_value()) return "no finished runs";
  char buf[32];
  std::snprintf(buf, sizeof(buf), "%.1f%%", *rate * 100.0);
  return buf;
}

bool parse_metrics(const json_lite::Value& root, Metrics& out) {
  if (!root.is_object()) return false;
  out = Metrics{};
  if (const auto* t = root.find("telemetry")) {
    out.telemetry.runs = t->int_or("runs");
    out.telemetry.wins = t->int_or("wins");
    out.telemetry.losses = t->int_or("losses");
    if (const auto* v = t->find("win_rate")) {
      if (v->is_number()) {
        out.telemetry.win_rate = v->type == json_lite::Value::Type::Int
                                      ? static_cast<double>(v->int_val)
                                      : v->double_val;
      }
    }
    out.telemetry.events = t->int_or("events");
    out.telemetry.source = t->string_or("source");
  }
  if (const auto* l = root.find("ledger")) {
    out.ledger.gross_cents = l->int_or("gross_cents");
    out.ledger.cost_cents = l->int_or("cost_cents");
    out.ledger.net_cents = l->int_or("net_cents");
    out.ledger.entries = l->int_or("entries");
  }
  out.markdown = root.string_or("markdown");
  out.disclaimer = root.string_or("disclaimer");
  return true;
}

bool parse_workflow_check(const json_lite::Value& root, WorkflowCheck& out) {
  if (!root.is_object()) return false;
  out = WorkflowCheck{};
  out.ok = root.bool_or("ok");
  if (const auto* ws = root.find("workflows")) {
    if (ws->is_array()) {
      for (const auto& w : ws->arr_val) {
        WorkflowItem item;
        item.name = w.string_or("name");
        item.format = w.string_or("format");
        if (const auto* iss = w.find("issues")) {
          if (iss->is_array()) {
            for (const auto& i : iss->arr_val) {
              if (i.is_string()) item.issues.push_back(i.str_val);
            }
          }
        }
        out.workflows.push_back(std::move(item));
      }
    }
  }
  return true;
}

std::string summarize_telemetry(const Telemetry& t) {
  char buf[256];
  std::snprintf(buf, sizeof(buf), "%lld runs · %lld wins · %lld losses · %s · %lld events · source %s",
                static_cast<long long>(t.runs), static_cast<long long>(t.wins),
                static_cast<long long>(t.losses), format_win_rate(t.win_rate).c_str(),
                static_cast<long long>(t.events), t.source.c_str());
  return buf;
}

std::string summarize_ledger(const LedgerSummary& l) {
  char buf[256];
  std::snprintf(buf, sizeof(buf), "Gross %s · cost %s · net %s · %lld ledger entries",
                money(l.gross_cents).c_str(), money(l.cost_cents).c_str(), money(l.net_cents).c_str(),
                static_cast<long long>(l.entries));
  return buf;
}

// ---- Mutant Hunt (#647) -----------------------------------------------------

std::string hunt_verdict_label(HuntVerdict verdict) {
  switch (verdict) {
    case HuntVerdict::Untested:
      return "UNTESTED";
    case HuntVerdict::Killed:
      return "KILLED";
    case HuntVerdict::Survived:
      return "SURVIVED";
    case HuntVerdict::BrokenTest:
      return "BROKEN TEST";
  }
  return "UNTESTED";
}

std::string hunt_verdict_tone(HuntVerdict verdict) {
  switch (verdict) {
    case HuntVerdict::Untested:
      return "muted";
    case HuntVerdict::Killed:
      return "ok";
    case HuntVerdict::Survived:
      return "warn";
    case HuntVerdict::BrokenTest:
      return "error";
  }
  return "muted";
}

std::string compute_unified_diff(const std::string& left_label,
                                 const std::string& left_text,
                                 const std::string& right_label,
                                 const std::string& right_text,
                                 int context_lines) {
  const auto a = split_lines(left_text);
  const auto b = split_lines(right_text);
  const auto ops = lcs_diff_ops(a, b);
  if (context_lines < 0) context_lines = 0;

  std::vector<std::size_t> changed;
  for (std::size_t i = 0; i < ops.size(); ++i) {
    if (ops[i].tag != ' ') changed.push_back(i);
  }
  if (changed.empty()) return {};

  std::ostringstream out;
  out << "--- " << left_label << "\n";
  out << "+++ " << right_label << "\n";

  const std::size_t ctx = static_cast<std::size_t>(context_lines);
  std::size_t idx = 0;
  while (idx < changed.size()) {
    const std::size_t hunk_start = changed[idx] > ctx ? changed[idx] - ctx : 0;
    std::size_t hunk_end = std::min(ops.size() - 1, changed[idx] + ctx);
    while (idx + 1 < changed.size() && changed[idx + 1] <= hunk_end + ctx + 1) {
      ++idx;
      hunk_end = std::min(ops.size() - 1, changed[idx] + ctx);
    }

    int left_start = 1;
    int right_start = 1;
    for (std::size_t k = 0; k < hunk_start; ++k) {
      if (ops[k].tag != '+') ++left_start;
      if (ops[k].tag != '-') ++right_start;
    }
    int left_count = 0;
    int right_count = 0;
    for (std::size_t k = hunk_start; k <= hunk_end; ++k) {
      if (ops[k].tag != '+') ++left_count;
      if (ops[k].tag != '-') ++right_count;
    }
    if (left_count == 0 && left_start > 0) --left_start;
    if (right_count == 0 && right_start > 0) --right_start;

    out << "@@ -" << left_start << "," << left_count
        << " +" << right_start << "," << right_count << " @@\n";
    for (std::size_t k = hunk_start; k <= hunk_end; ++k) {
      out << ops[k].tag << ops[k].line << "\n";
    }
    ++idx;
  }
  return out.str();
}

std::vector<MutantChallenge> default_mutant_challenges() {
  std::vector<MutantChallenge> list;

  auto make_challenge = [](std::string id,
                           std::string title,
                           std::string kind,
                           std::string file_path,
                           std::string module_name,
                           std::string function_name,
                           std::string orig,
                           std::string mut) {
    MutantChallenge m;
    m.id = std::move(id);
    m.title = std::move(title);
    m.kind = std::move(kind);
    m.file_path = std::move(file_path);
    m.module_name = std::move(module_name);
    m.function_name = std::move(function_name);
    m.original_source = std::move(orig);
    m.mutant_source = std::move(mut);
    m.line_number = first_diff_line(m.original_source, m.mutant_source);
    m.unified_diff = compute_unified_diff("a/" + m.file_path, m.original_source,
                                          "b/" + m.file_path + " (mutant)", m.mutant_source);
    m.status = "SURVIVED";
    m.runnable = true;
    return m;
  };

  list.push_back(make_challenge(
      "mut-01-boundary-le",
      "Budget ceiling boundary (< vs <=)",
      "boundary",
      "harness/budget_guard.py",
      "budget_guard.py",
      "within_budget",
      "def within_budget(spent: int, limit: int) -> bool:\n"
      "    \"\"\"Return True only while spent remains strictly below limit.\"\"\"\n"
      "    if limit < 0 or spent < 0:\n"
      "        raise ValueError(\"budget values must be non-negative\")\n"
      "    return spent < limit\n",
      "def within_budget(spent: int, limit: int) -> bool:\n"
      "    \"\"\"Return True only while spent remains strictly below limit.\"\"\"\n"
      "    if limit < 0 or spent < 0:\n"
      "        raise ValueError(\"budget values must be non-negative\")\n"
      "    return spent <= limit\n"));

  list.push_back(make_challenge(
      "mut-02-flipped-op",
      "Armor pierce subtraction (- vs +)",
      "flipped_operator",
      "combat/damage_calc.py",
      "damage_calc.py",
      "net_damage",
      "def net_damage(raw_damage: int, armor: int, pierce: int) -> int:\n"
      "    \"\"\"Apply armor reduced by pierce, clamped at zero.\"\"\"\n"
      "    if raw_damage < 0 or armor < 0 or pierce < 0:\n"
      "        raise ValueError(\"inputs must be non-negative\")\n"
      "    effective_armor = max(0, armor - pierce)\n"
      "    return max(0, raw_damage - effective_armor)\n",
      "def net_damage(raw_damage: int, armor: int, pierce: int) -> int:\n"
      "    \"\"\"Apply armor reduced by pierce, clamped at zero.\"\"\"\n"
      "    if raw_damage < 0 or armor < 0 or pierce < 0:\n"
      "        raise ValueError(\"inputs must be non-negative\")\n"
      "    effective_armor = max(0, armor + pierce)\n"
      "    return max(0, raw_damage - effective_armor)\n"));

  list.push_back(make_challenge(
      "mut-03-missing-guard",
      "Negative weight validation guard removed",
      "missing_guard",
      "harness/weight_norm.py",
      "weight_norm.py",
      "normalize_weights",
      "def normalize_weights(weights: list[float]) -> list[float]:\n"
      "    \"\"\"Normalize non-negative weights to sum to 1.0.\"\"\"\n"
      "    if not weights:\n"
      "        return []\n"
      "    if any(w < 0.0 for w in weights):\n"
      "        raise ValueError(\"weights must be non-negative\")\n"
      "    total = sum(weights)\n"
      "    if total <= 0.0:\n"
      "        raise ValueError(\"total weight must be positive\")\n"
      "    return [w / total for w in weights]\n",
      "def normalize_weights(weights: list[float]) -> list[float]:\n"
      "    \"\"\"Normalize non-negative weights to sum to 1.0.\"\"\"\n"
      "    if not weights:\n"
      "        return []\n"
      "    total = sum(weights)\n"
      "    if total <= 0.0:\n"
      "        raise ValueError(\"total weight must be positive\")\n"
      "    return [w / total for w in weights]\n"));

  list.push_back(make_challenge(
      "mut-04-altered-const",
      "Streak bonus threshold constant (3 vs 4)",
      "altered_constant",
      "scoring/streak_bonus.py",
      "streak_bonus.py",
      "streak_bonus",
      "def streak_bonus(wins: int, base: int = 10) -> int:\n"
      "    \"\"\"Grant +5 per win once wins reaches 3 (including the 3rd win).\"\"\"\n"
      "    if wins < 0:\n"
      "        raise ValueError(\"wins must be non-negative\")\n"
      "    if wins < 3:\n"
      "        return base\n"
      "    return base + (wins - 2) * 5\n",
      "def streak_bonus(wins: int, base: int = 10) -> int:\n"
      "    \"\"\"Grant +5 per win once wins reaches 3 (including the 3rd win).\"\"\"\n"
      "    if wins < 0:\n"
      "        raise ValueError(\"wins must be non-negative\")\n"
      "    if wins < 4:\n"
      "        return base\n"
      "    return base + (wins - 2) * 5\n"));

  list.push_back(make_challenge(
      "mut-05-off-by-one",
      "Rolling window final slice (+ 1 dropped)",
      "off_by_one",
      "telemetry/window_stats.py",
      "window_stats.py",
      "rolling_window_max",
      "def rolling_window_max(values: list[int], width: int) -> list[int]:\n"
      "    \"\"\"Return max of every contiguous window of length width.\"\"\"\n"
      "    if width <= 0:\n"
      "        raise ValueError(\"width must be positive\")\n"
      "    if width > len(values):\n"
      "        return []\n"
      "    return [max(values[i : i + width]) for i in range(len(values) - width + 1)]\n",
      "def rolling_window_max(values: list[int], width: int) -> list[int]:\n"
      "    \"\"\"Return max of every contiguous window of length width.\"\"\"\n"
      "    if width <= 0:\n"
      "        raise ValueError(\"width must be positive\")\n"
      "    if width > len(values):\n"
      "        return []\n"
      "    return [max(values[i : i + width]) for i in range(len(values) - width)]\n"));

  return list;
}

std::string default_test_stub(const MutantChallenge&) {
  return "def test_mutant():\n"
         "    # Write assertions that pass on the original function\n"
         "    # and fail on the mutated function.\n"
         "    pass\n";
}

bool parse_mutant_report(const std::string& raw_text,
                         std::vector<MutantChallenge>& out,
                         std::string* error) {
  out.clear();
  const std::string trimmed = trim_ascii(raw_text);
  if (trimmed.empty()) {
    if (error) *error = "Empty mutant report.";
    return false;
  }

  std::vector<json_lite::Value> raw_items;
  json_lite::Value root;
  if (json_lite::parse(trimmed, root)) {
    if (root.is_array()) {
      raw_items = root.arr_val;
    } else if (root.is_object()) {
      const json_lite::Value* arr = nullptr;
      for (const char* key : {"mutants", "survivors", "results", "rows", "items"}) {
        if (const auto* candidate = root.find(key); candidate && candidate->is_array()) {
          arr = candidate;
          break;
        }
      }
      if (arr) {
        raw_items = arr->arr_val;
      } else {
        raw_items.push_back(root);
      }
    } else {
      if (error) *error = "Mutant JSON root must be an object or array.";
      return false;
    }
  } else {
    // Fallback: JSONL (one JSON object per non-empty line).
    std::istringstream iss(trimmed);
    std::string line;
    int line_no = 0;
    while (std::getline(iss, line)) {
      ++line_no;
      const std::string lt = trim_ascii(line);
      if (lt.empty()) continue;
      json_lite::Value item;
      if (!json_lite::parse(lt, item) || !item.is_object()) {
        if (error) {
          *error = "Invalid JSON/JSONL at line " + std::to_string(line_no) + ".";
        }
        out.clear();
        return false;
      }
      raw_items.push_back(std::move(item));
    }
  }

  if (raw_items.empty()) {
    if (error) *error = "No mutant records found.";
    return false;
  }

  int ordinal = 0;
  for (const auto& item : raw_items) {
    ++ordinal;
    bool skipped = false;
    MutantChallenge m;
    if (!parse_one_mutant_object(item, ordinal, skipped, m)) {
      if (error) {
        *error = "Mutant record #" + std::to_string(ordinal) +
                 " lacks source/diff fields.";
      }
      out.clear();
      return false;
    }
    if (!skipped) out.push_back(std::move(m));
  }
  return true;
}

HuntVerdict evaluate_hunt_verdict(const MutantRunOutcome& original,
                                  const MutantRunOutcome& mutant) {
  if (!original.started || original.timed_out || original.exit_code != 0) {
    return HuntVerdict::BrokenTest;
  }
  if (!mutant.started || mutant.timed_out || mutant.exit_code != 0) {
    return HuntVerdict::Killed;
  }
  return HuntVerdict::Survived;
}

std::string format_run_log(const MutantRunOutcome& outcome) {
  std::ostringstream out;
  if (!outcome.started) {
    out << "NOT STARTED (exit " << outcome.exit_code << ")";
  } else if (outcome.timed_out) {
    out << "TIMED OUT";
  } else if (outcome.exit_code == 0) {
    out << "PASSED (exit 0)";
  } else {
    out << "FAILED (exit " << outcome.exit_code << ")";
  }
  const std::string stdout_trimmed = trim_ascii(outcome.stdout_text);
  const std::string stderr_trimmed = trim_ascii(outcome.stderr_text);
  if (!stdout_trimmed.empty()) {
    out << "\n[stdout]\n" << stdout_trimmed;
  }
  if (!stderr_trimmed.empty()) {
    out << "\n[stderr / traceback]\n" << stderr_trimmed;
  }
  return out.str();
}

std::string format_run_comparison(const MutantRunOutcome& original,
                                  const MutantRunOutcome& mutant,
                                  HuntVerdict verdict) {
  const std::string orig_log = format_run_log(original);
  const std::string mut_log = format_run_log(mutant);

  std::ostringstream out;
  out << "VERDICT: " << hunt_verdict_label(verdict) << "\n";
  if (verdict == HuntVerdict::Killed) {
    out << "Original passed and mutant failed — surviving mutant killed!\n";
  } else if (verdict == HuntVerdict::Survived) {
    out << "Passed on both original and mutant — mutant still survives.\n";
  } else if (verdict == HuntVerdict::BrokenTest) {
    out << "Test failed on the original function — fix the test so it holds on original first.\n";
  }

  out << "\n=== Original Run ===\n" << orig_log << "\n";
  out << "\n=== Mutant Run ===\n" << mut_log << "\n";

  const std::string diff = compute_unified_diff("original_run", orig_log, "mutant_run", mut_log);
  if (!diff.empty()) {
    out << "\n=== Output / Traceback Diff ===\n" << diff;
  }
  return out.str();
}

MutantHuntSession::MutantHuntSession() { load_defaults(); }

void MutantHuntSession::load_challenges(std::vector<MutantChallenge> challenges) {
  challenges_ = std::move(challenges);
  states_.clear();
  states_.reserve(challenges_.size());
  for (const auto& c : challenges_) {
    MutantState s;
    s.user_test_code = default_test_stub(c);
    states_.push_back(std::move(s));
  }
  selected_index_ = challenges_.empty() ? -1 : 0;
}

void MutantHuntSession::load_defaults() {
  load_challenges(default_mutant_challenges());
}

void MutantHuntSession::select(int index) {
  if (index >= 0 && index < count()) {
    selected_index_ = index;
  } else if (challenges_.empty()) {
    selected_index_ = -1;
  }
}

const MutantChallenge* MutantHuntSession::challenge_at(int index) const {
  if (index < 0 || index >= count()) return nullptr;
  return &challenges_[static_cast<std::size_t>(index)];
}

const MutantState* MutantHuntSession::state_at(int index) const {
  if (index < 0 || index >= static_cast<int>(states_.size())) return nullptr;
  return &states_[static_cast<std::size_t>(index)];
}

void MutantHuntSession::set_user_test_code(int index, std::string code) {
  if (index < 0 || index >= static_cast<int>(states_.size())) return;
  states_[static_cast<std::size_t>(index)].user_test_code = std::move(code);
}

void MutantHuntSession::reset_user_test_code(int index) {
  if (index < 0 || index >= static_cast<int>(states_.size())) return;
  auto& st = states_[static_cast<std::size_t>(index)];
  st.user_test_code = default_test_stub(challenges_[static_cast<std::size_t>(index)]);
  st.verdict = HuntVerdict::Untested;
  st.original_log.clear();
  st.mutant_log.clear();
  st.comparison_text.clear();
  st.attempts = 0;
}

HuntVerdict MutantHuntSession::record_run(int index,
                                          const MutantRunOutcome& original,
                                          const MutantRunOutcome& mutant) {
  if (index < 0 || index >= static_cast<int>(states_.size())) {
    return HuntVerdict::BrokenTest;
  }
  auto& st = states_[static_cast<std::size_t>(index)];
  const HuntVerdict v = evaluate_hunt_verdict(original, mutant);
  st.verdict = v;
  st.original_log = format_run_log(original);
  st.mutant_log = format_run_log(mutant);
  st.comparison_text = format_run_comparison(original, mutant, v);
  ++st.attempts;
  return v;
}

HuntProgress MutantHuntSession::progress() const {
  HuntProgress p;
  p.total = count();
  for (const auto& st : states_) {
    switch (st.verdict) {
      case HuntVerdict::Killed:
        ++p.killed;
        break;
      case HuntVerdict::Survived:
        ++p.survived;
        break;
      case HuntVerdict::BrokenTest:
        ++p.broken;
        break;
      case HuntVerdict::Untested:
        ++p.untested;
        break;
    }
  }
  p.kill_rate = p.total > 0 ? static_cast<double>(p.killed) / static_cast<double>(p.total) : 0.0;
  return p;
}

std::string MutantHuntSession::summarize_progress() const {
  const HuntProgress p = progress();
  char buf[160];
  std::snprintf(buf, sizeof(buf),
                "%d / %d killed (%.1f%%) · %d survived · %d broken · %d untested",
                p.killed, p.total, p.kill_rate * 100.0, p.survived, p.broken, p.untested);
  return buf;
}

}  // namespace rp::dashboard::report
