#include "playtests_model.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstdio>
#include <set>

namespace rp::dashboard::playtests {

std::string format_bytes(int64_t bytes) {
  char buf[48];
  if (bytes >= 1024LL * 1024) {
    std::snprintf(buf, sizeof buf, "%.1f MB", static_cast<double>(bytes) / (1024.0 * 1024.0));
  } else if (bytes >= 1024) {
    std::snprintf(buf, sizeof buf, "%.1f KB", static_cast<double>(bytes) / 1024.0);
  } else {
    std::snprintf(buf, sizeof buf, "%lld B", static_cast<long long>(bytes));
  }
  return buf;
}

std::string format_duration(std::optional<double> seconds) {
  if (!seconds || *seconds < 0) return "-";
  const auto total = static_cast<int64_t>(std::llround(*seconds));
  char buf[48];
  if (total >= 3600) {
    std::snprintf(buf, sizeof buf, "%lld:%02lld:%02lld", static_cast<long long>(total / 3600),
                  static_cast<long long>((total / 60) % 60), static_cast<long long>(total % 60));
  } else {
    std::snprintf(buf, sizeof buf, "%lld:%02lld", static_cast<long long>(total / 60),
                  static_cast<long long>(total % 60));
  }
  return buf;
}

std::string format_score(std::optional<double> v) {
  if (!v) return "-";
  char buf[32];
  std::snprintf(buf, sizeof buf, "%.1f", *v);
  return buf;
}

std::string build_label(const std::string& commit, const std::string& version) {
  const std::string c = commit.size() > 10 ? commit.substr(0, 10) : commit;
  if (c.empty()) return version;
  if (version.empty()) return c;
  return version + " (" + c + ")";
}

std::optional<double> score_average(const Session& s) {
  double sum = 0;
  int n = 0;
  for (const auto& v : s.scores) {
    if (v) {
      sum += *v;
      ++n;
    }
  }
  if (n == 0) return std::nullopt;
  return sum / n;
}

std::vector<std::pair<std::string, std::string>> summary_rows(const TelemetrySummary& s) {
  std::vector<std::pair<std::string, std::string>> rows;
  if (!s.present) return rows;
  auto n = [](int64_t v) { return std::to_string(v); };
  rows.emplace_back("Run id", s.run_id.empty() ? "-" : s.run_id);
  rows.emplace_back("Events", n(s.events) + (s.malformed_lines > 0
                                               ? " (" + n(s.malformed_lines) + " malformed)"
                                               : ""));
  rows.emplace_back("Fights", n(s.fights));
  rows.emplace_back("Wins / losses", n(s.wins) + " / " + n(s.losses));
  if (s.wins + s.losses > 0) {
    char buf[32];
    std::snprintf(buf, sizeof buf, "%.0f%%", 100.0 * static_cast<double>(s.wins) /
                                                 static_cast<double>(s.wins + s.losses));
    rows.emplace_back("Win rate", buf);
  }
  rows.emplace_back("Cards played", n(s.cards_played));
  rows.emplace_back("Stance changes", n(s.stance_changes));
  rows.emplace_back("Turns", n(s.turns_total));
  std::string bands;
  for (const auto& b : s.meter_bands) {
    if (!bands.empty()) bands += ", ";
    bands += b.first + ": " + n(b.second);
  }
  rows.emplace_back("Meter bands", bands.empty() ? "-" : bands);
  rows.emplace_back("Run length", format_duration(s.run_length_s));
  std::string outcome = s.run_finished ? (s.run_won ? (*s.run_won ? "won" : "lost") : "finished")
                                       : "unfinished";
  rows.emplace_back("Outcome", outcome);
  return rows;
}

bool metric_valid(const std::string& metric) {
  if (metric == "avg") return true;
  for (const char* n : kScoreNames) {
    if (metric == n) return true;
  }
  return false;
}

std::vector<ChartPoint> chart_points(const std::vector<CompareGroup>& groups,
                                     const std::string& metric) {
  std::vector<const CompareGroup*> order;
  for (const auto& g : groups) order.push_back(&g);
  std::stable_sort(order.begin(), order.end(), [](const CompareGroup* a, const CompareGroup* b) {
    return a->first_at < b->first_at;  // ISO timestamps sort lexically
  });
  std::vector<ChartPoint> pts;
  for (const auto* g : order) {
    for (const auto& kv : g->mean) {
      if (kv.first == metric) {
        pts.push_back({g->key.empty() ? "(none)" : g->key, kv.second, g->n});
        break;
      }
    }
  }
  return pts;
}

}  // namespace rp::dashboard::playtests
