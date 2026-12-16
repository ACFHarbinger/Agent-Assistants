// Qt-free core of ca-topology: data, graph, scene layout and camera (lane S5).

#include "topology_core.hpp"

#include <algorithm>
#include <charconv>
#include <cstdio>
#include <cmath>
#include <map>
#include <set>
#include <tuple>

namespace rp::dashboard::ca_topology {

namespace {

using json_util::JsonArray;
using json_util::JsonObject;
using json_util::JsonValue;

constexpr int64_t kHourMs = 3600LL * 1000LL;
constexpr int64_t kDayMs = 24LL * kHourMs;

// ------------------------------------------------------------------ time parsing

bool digits(const std::string& s, std::size_t pos, std::size_t count, int& out) {
  if (pos + count > s.size()) return false;
  int value = 0;
  for (std::size_t i = pos; i < pos + count; ++i) {
    if (s[i] < '0' || s[i] > '9') return false;
    value = value * 10 + (s[i] - '0');
  }
  out = value;
  return true;
}

// Days since 1970-01-01 of a proleptic Gregorian date (Howard Hinnant's algorithm).
int64_t days_from_civil(int64_t y, unsigned m, unsigned d) {
  y -= m <= 2 ? 1 : 0;
  const int64_t era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + static_cast<int64_t>(doe) - 719468;
}

bool leap(int y) { return (y % 4 == 0 && y % 100 != 0) || y % 400 == 0; }

int days_in_month(int y, int m) {
  static constexpr int kDays[] = {31, 28, 31, 30, 31, 30, 31, 31, 30, 31, 30, 31};
  return m == 2 && leap(y) ? 29 : kDays[m - 1];
}

// ------------------------------------------------------------------ JSON helpers

std::string str_field(const JsonObject& row, const char* key) {
  auto it = row.find(key);
  return it == row.end() ? std::string() : it->second.as_string("");
}

int64_t int_field(const JsonObject& row, const char* key) {
  auto it = row.find(key);
  return it == row.end() ? 0 : it->second.as_int(0);
}

double num_field(const JsonObject& row, const char* key) {
  auto it = row.find(key);
  return it == row.end() ? 0.0 : it->second.as_double(0.0);
}

bool bool_field(const JsonObject& row, const char* key) {
  auto it = row.find(key);
  return it != row.end() && it->second.as_bool(false);
}

bool parse_array(const std::string& json, const char* what, JsonValue& root, std::string* error) {
  std::string parse_error;
  if (!json_util::json_parse(json, root, &parse_error)) {
    if (error) *error = std::string(what) + " reply is not JSON: " + parse_error;
    return false;
  }
  if (!root.is_array()) {
    if (error) *error = std::string(what) + " reply is not a JSON array";
    return false;
  }
  return true;
}

template <typename Row, typename Read>
bool parse_rows(const std::string& json, const char* what, std::vector<Row>& out, std::string* error,
                Read read) {
  JsonValue root;
  if (!parse_array(json, what, root, error)) return false;
  out.clear();
  for (const JsonValue& item : *root.as_array()) {
    if (const JsonObject* row = item.as_object()) out.push_back(read(*row));
  }
  return true;
}

}  // namespace

// ==================================================================== time windows

std::vector<WindowPreset> window_presets() {
  return {WindowPreset::k1h, WindowPreset::k24h, WindowPreset::k7d, WindowPreset::k30d,
          WindowPreset::kAll};
}

std::string window_id(WindowPreset preset) {
  switch (preset) {
    case WindowPreset::k1h: return "1h";
    case WindowPreset::k24h: return "24h";
    case WindowPreset::k7d: return "7d";
    case WindowPreset::k30d: return "30d";
    case WindowPreset::kAll: return "all";
  }
  return "24h";
}

std::optional<WindowPreset> parse_window(const std::string& id) {
  for (WindowPreset preset : window_presets()) {
    if (window_id(preset) == id) return preset;
  }
  return std::nullopt;
}

std::string hub_window_label(WindowPreset preset) {
  return preset == WindowPreset::kAll ? "all time" : "last " + window_id(preset);
}

std::optional<int64_t> window_since_ms(WindowPreset preset, int64_t now_ms) {
  switch (preset) {
    case WindowPreset::k1h: return now_ms - kHourMs;
    case WindowPreset::k24h: return now_ms - kDayMs;
    case WindowPreset::k7d: return now_ms - 7 * kDayMs;
    case WindowPreset::k30d: return now_ms - 30 * kDayMs;
    case WindowPreset::kAll: return std::nullopt;
  }
  return std::nullopt;
}

std::optional<int64_t> parse_hub_time(const std::string& value) {
  // YYYY-MM-DD[THH:MM[:SS[.fff...]][Z|±HH:MM]]
  int year = 0, month = 0, day = 0;
  if (value.size() < 10 || !digits(value, 0, 4, year) || value[4] != '-' ||
      !digits(value, 5, 2, month) || value[7] != '-' || !digits(value, 8, 2, day)) {
    return std::nullopt;
  }
  if (month < 1 || month > 12 || day < 1 || day > days_in_month(year, month)) return std::nullopt;
  int64_t ms = days_from_civil(year, static_cast<unsigned>(month), static_cast<unsigned>(day)) * kDayMs;
  std::size_t pos = 10;
  if (pos == value.size()) return ms;  // a date alone is UTC midnight
  if (value[pos] != 'T' && value[pos] != 't') return std::nullopt;
  ++pos;
  int hour = 0, minute = 0, second = 0;
  if (!digits(value, pos, 2, hour) || pos + 2 >= value.size() || value[pos + 2] != ':' ||
      !digits(value, pos + 3, 2, minute)) {
    return std::nullopt;
  }
  pos += 5;
  if (pos < value.size() && value[pos] == ':') {
    if (!digits(value, pos + 1, 2, second)) return std::nullopt;
    pos += 3;
  }
  if (hour > 23 || minute > 59 || second > 59) return std::nullopt;
  int millis = 0;
  if (pos < value.size() && value[pos] == '.') {
    ++pos;
    const std::size_t start = pos;
    while (pos < value.size() && value[pos] >= '0' && value[pos] <= '9') {
      if (pos - start < 3) millis = millis * 10 + (value[pos] - '0');
      ++pos;
    }
    if (pos == start) return std::nullopt;
    for (std::size_t n = pos - start; n < 3; ++n) millis *= 10;  // ".5" is 500 ms
  }
  int64_t offset_minutes = 0;
  if (pos < value.size()) {
    const char sign = value[pos];
    if (sign == 'Z' || sign == 'z') {
      ++pos;
    } else if (sign == '+' || sign == '-') {
      int oh = 0, om = 0;
      if (!digits(value, pos + 1, 2, oh) || pos + 3 >= value.size() || value[pos + 3] != ':' ||
          !digits(value, pos + 4, 2, om) || oh > 23 || om > 59) {
        return std::nullopt;
      }
      offset_minutes = (sign == '+' ? 1 : -1) * (oh * 60 + om);
      pos += 6;
    } else {
      return std::nullopt;
    }
  }
  if (pos != value.size()) return std::nullopt;
  ms += (static_cast<int64_t>(hour) * 3600 + minute * 60 + second) * 1000 + millis;
  return ms - offset_minutes * 60 * 1000;
}

bool in_hub_window(const std::string& value, WindowPreset preset, int64_t now_ms) {
  const auto ms = parse_hub_time(value);
  if (!ms) return false;
  const auto since = window_since_ms(preset, now_ms);
  return (!since || *ms >= *since) && *ms <= now_ms;
}

// ==================================================================== data

bool parse_agents(const std::string& json, std::vector<Agent>& out, std::string* error) {
  return parse_rows(json, "/ca/agents", out, error, [](const JsonObject& row) {
    return Agent{str_field(row, "id"), str_field(row, "display_name")};
  });
}

bool parse_metrics(const std::string& json, std::vector<Metric>& out, std::string* error) {
  return parse_rows(json, "/ca/metrics", out, error, [](const JsonObject& row) {
    Metric m;
    m.agent_id = str_field(row, "agent_id");
    m.lines_written = int_field(row, "lines_written");
    m.tokens_used = int_field(row, "tokens_used");
    m.tokens_cached = int_field(row, "tokens_cached");
    m.provider_calls = int_field(row, "provider_calls");
    return m;
  });
}

bool parse_budget(const std::string& json, std::optional<Budget>& out, std::string* error) {
  JsonValue root;
  std::string parse_error;
  out.reset();
  if (!json_util::json_parse(json, root, &parse_error)) {
    if (error) *error = "/ca/budget reply is not JSON: " + parse_error;
    return false;
  }
  if (root.is_null()) return true;
  const JsonObject* row = root.as_object();
  if (!row) {
    if (error) *error = "/ca/budget reply is not an object or null";
    return false;
  }
  Budget b;
  b.agent_id = str_field(*row, "agent_id");
  b.limit_units = num_field(*row, "limit_units");
  b.spent_units = num_field(*row, "spent_units");
  b.paused = bool_field(*row, "paused");
  out = b;
  return true;
}

bool parse_messages(const std::string& json, std::vector<Message>& out, std::string* error) {
  return parse_rows(json, "/ca/messages", out, error, [](const JsonObject& row) {
    Message m;
    m.id = str_field(row, "id");
    m.from_agent = str_field(row, "from_agent");
    m.to_agent = str_field(row, "to_agent");
    m.kind = str_field(row, "kind");
    m.status = str_field(row, "status");
    m.created_at = str_field(row, "created_at");
    m.body = str_field(row, "body");
    return m;
  });
}

bool parse_wakes(const std::string& json, std::vector<Wake>& out, std::string* error) {
  return parse_rows(json, "/ca/wakes", out, error, [](const JsonObject& row) {
    Wake w;
    w.id = str_field(row, "id");
    w.target_agent = str_field(row, "target_agent");
    w.status = str_field(row, "status");
    w.created_at = str_field(row, "created_at");
    return w;
  });
}

std::string budget_path(const std::string& agent_id) {
  return "/ca/budget?agent=" + json_util::url_encode(agent_id);
}

// ==================================================================== coverage

ListCoverage list_coverage(const std::vector<std::string>& created_at, std::size_t limit,
                           WindowPreset preset, int64_t now_ms) {
  if (created_at.size() < limit) return {std::nullopt, false};
  int64_t start = kNoCoverage;
  for (const std::string& at : created_at) {
    if (const auto ms = parse_hub_time(at); ms && *ms < start) start = *ms;
  }
  const auto since = window_since_ms(preset, now_ms);
  return {start, !since || *since < start};
}

Coverage topology_coverage(const std::vector<Message>& messages, const std::vector<Wake>& wakes,
                           WindowPreset preset, int64_t now_ms) {
  std::vector<std::string> m_at, w_at;
  for (const Message& m : messages) m_at.push_back(m.created_at);
  for (const Wake& w : wakes) w_at.push_back(w.created_at);
  const ListCoverage m = list_coverage(m_at, kMessageListLimit, preset, now_ms);
  const ListCoverage w = list_coverage(w_at, kWakeListLimit, preset, now_ms);
  return {m.partial, w.partial, m.coverage_start, w.coverage_start};
}

bool any_partial(const Coverage& coverage) {
  return coverage.messages_partial || coverage.wakes_partial;
}

std::optional<std::string> partial_lists_label(const Coverage& coverage) {
  if (coverage.messages_partial && coverage.wakes_partial) return "messages and wakes";
  if (coverage.messages_partial) return "messages";
  if (coverage.wakes_partial) return "wakes";
  return std::nullopt;
}

bool is_goal_message(const Message& message) {
  return message.body.rfind(kGoalBodyPrefix, 0) == 0;
}

TopologyData filter_topology_data(const TopologyData& data, const std::optional<std::string>& agent_id,
                                  bool keep_peers) {
  if (!agent_id) return data;
  TopologyData out;
  std::set<std::string> keep{*agent_id};
  for (const Message& m : data.messages) {
    if (m.from_agent != *agent_id && m.to_agent != *agent_id) continue;
    out.messages.push_back(m);
    if (keep_peers) {
      keep.insert(m.from_agent);
      keep.insert(m.to_agent);
    }
  }
  for (const Agent& a : data.agents)
    if (keep.count(a.id)) out.agents.push_back(a);
  for (const Metric& m : data.metrics)
    if (keep.count(m.agent_id)) out.metrics.push_back(m);
  for (const Budget& b : data.budgets)
    if (keep.count(b.agent_id)) out.budgets.push_back(b);
  for (const Wake& w : data.wakes)
    if (keep.count(w.target_agent)) out.wakes.push_back(w);
  return out;
}

}  // namespace rp::dashboard::ca_topology
