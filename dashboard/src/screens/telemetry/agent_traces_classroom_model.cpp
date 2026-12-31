// Qt-free Classroom view model for Agent Traces.

#include "agent_traces_classroom_model.hpp"

#include <algorithm>
#include <cctype>
#include <chrono>
#include <map>
#include <optional>
#include <sstream>

namespace rp::dashboard::telemetry {

void parse_classroom_session_fields(const json_lite::Value& sv, TraceSessionRow& row) {
  row.has_last_input_context_tokens = false;
  row.last_input_context_tokens = 0;
  row.has_context_fill = false;
  row.context_fill = 0.0;
  row.last_event_at.clear();

  if (const auto* tokens = sv.find("last_input_context_tokens"); tokens && tokens->is_number()) {
    row.has_last_input_context_tokens = true;
    row.last_input_context_tokens =
        tokens->type == json_lite::Value::Type::Int
            ? tokens->int_val
            : static_cast<int64_t>(tokens->double_val);
  }
  if (const auto* fill = sv.find("context_fill"); fill && fill->is_number()) {
    row.has_context_fill = true;
    row.context_fill = fill->type == json_lite::Value::Type::Int
                           ? static_cast<double>(fill->int_val)
                           : fill->double_val;
    if (row.context_fill < 0.0) row.context_fill = 0.0;
    if (row.context_fill > 1.0) row.context_fill = 1.0;
  }
  if (const auto ts = sv.opt_string("last_event_at"); ts && !ts->empty()) {
    row.last_event_at = *ts;
  }
}

namespace {

std::string lower_copy(const std::string& s) {
  std::string out = s;
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return out;
}

std::string upper_copy(const std::string& s) {
  std::string out = s;
  std::transform(out.begin(), out.end(), out.begin(),
                 [](unsigned char c) { return static_cast<char>(std::toupper(c)); });
  return out;
}

int64_t days_from_civil(int y, unsigned m, unsigned d) {
  y -= m <= 2;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const unsigned yoe = static_cast<unsigned>(y - era * 400);
  const unsigned doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const unsigned doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return static_cast<int64_t>(era) * 146097 + static_cast<int64_t>(doe) - 719468;
}

bool parse_int(const std::string& s, std::size_t pos, std::size_t n, int& out) {
  if (pos + n > s.size()) return false;
  int value = 0;
  for (std::size_t i = 0; i < n; ++i) {
    const unsigned char c = static_cast<unsigned char>(s[pos + i]);
    if (!std::isdigit(c)) return false;
    value = value * 10 + (c - '0');
  }
  out = value;
  return true;
}

std::string recency_key(const TraceSessionRow& row) {
  if (!row.last_event_at.empty()) return row.last_event_at;
  if (!row.ended_at.empty()) return row.ended_at;
  return row.started_at;
}

bool session_newer(const TraceSessionRow& a, const TraceSessionRow& b) {
  const std::string ka = recency_key(a);
  const std::string kb = recency_key(b);
  if (ka != kb) return ka > kb;
  return a.session_id > b.session_id;
}

PinnedWatchTile tile_from_session(const TraceSessionRow& s) {
  PinnedWatchTile t;
  t.agent = lower_copy(s.agent);
  t.has_session = true;
  t.session_id = s.session_id;
  t.branch = s.branch;
  t.worktree = s.worktree;
  t.pill = compute_session_status_pill(s);
  t.latest_artifact = s.latest_artifact;
  t.latest_output = s.latest_output.empty() ? s.latest_artifact : s.latest_output;
  t.event_count = s.event_count;
  t.error_count = s.error_count;
  return t;
}

}  // namespace

const char* classroom_activity_name(ClassroomActivity activity) {
  switch (activity) {
    case ClassroomActivity::Working:
      return "working";
    case ClassroomActivity::Free:
      return "free";
    case ClassroomActivity::Quiet:
      return "quiet";
  }
  return "quiet";
}

const char* classroom_sprite_state_name(ClassroomSpriteState state) {
  switch (state) {
    case ClassroomSpriteState::Working:
      return "working";
    case ClassroomSpriteState::Free:
      return "free";
    case ClassroomSpriteState::Quiet:
      return "quiet";
    case ClassroomSpriteState::Flagged:
      return "flagged";
  }
  return "quiet";
}

std::optional<int64_t> parse_iso8601_utc(const std::string& iso) {
  if (iso.size() < 19) return std::nullopt;
  int year = 0, month = 0, day = 0, hour = 0, minute = 0, second = 0;
  if (!parse_int(iso, 0, 4, year) || iso[4] != '-' || !parse_int(iso, 5, 2, month) ||
      iso[7] != '-' || !parse_int(iso, 8, 2, day) || (iso[10] != 'T' && iso[10] != ' ') ||
      !parse_int(iso, 11, 2, hour) || iso[13] != ':' || !parse_int(iso, 14, 2, minute) ||
      iso[16] != ':' || !parse_int(iso, 17, 2, second)) {
    return std::nullopt;
  }
  if (month < 1 || month > 12 || day < 1 || day > 31 || hour > 23 || minute > 59 || second > 60) {
    return std::nullopt;
  }
  std::size_t pos = 19;
  if (pos < iso.size() && iso[pos] == '.') {
    ++pos;
    while (pos < iso.size() && std::isdigit(static_cast<unsigned char>(iso[pos]))) ++pos;
  }
  int offset_sec = 0;
  if (pos < iso.size() && (iso[pos] == 'Z' || iso[pos] == 'z')) {
    ++pos;
  } else if (pos < iso.size() && (iso[pos] == '+' || iso[pos] == '-')) {
    const int sign = iso[pos] == '-' ? -1 : 1;
    ++pos;
    int oh = 0, om = 0;
    if (!parse_int(iso, pos, 2, oh)) return std::nullopt;
    pos += 2;
    if (pos < iso.size() && iso[pos] == ':') ++pos;
    if (pos + 2 <= iso.size()) {
      if (!parse_int(iso, pos, 2, om)) return std::nullopt;
      pos += 2;
    }
    offset_sec = sign * (oh * 3600 + om * 60);
  }
  const int64_t days = days_from_civil(year, static_cast<unsigned>(month), static_cast<unsigned>(day));
  return days * 86400 + hour * 3600 + minute * 60 + second - offset_sec;
}

int64_t classroom_now_unix() {
  return std::chrono::duration_cast<std::chrono::seconds>(
             std::chrono::system_clock::now().time_since_epoch())
      .count();
}

ClassroomActivity classroom_activity_for_age(int64_t age_seconds) {
  if (age_seconds < 0) return ClassroomActivity::Quiet;
  if (age_seconds < kClassroomWorkingMaxAgeSec) return ClassroomActivity::Working;
  if (age_seconds < kClassroomFreeMaxAgeSec) return ClassroomActivity::Free;
  return ClassroomActivity::Quiet;
}

ClassroomSpriteState classroom_sprite_state(ClassroomActivity activity,
                                            const std::string& max_severity) {
  const std::string sev = upper_copy(max_severity);
  if (!sev.empty() && sev != "CLEAN") return ClassroomSpriteState::Flagged;
  switch (activity) {
    case ClassroomActivity::Working:
      return ClassroomSpriteState::Working;
    case ClassroomActivity::Free:
      return ClassroomSpriteState::Free;
    case ClassroomActivity::Quiet:
      return ClassroomSpriteState::Quiet;
  }
  return ClassroomSpriteState::Quiet;
}

std::string classroom_sprite_key(const std::string& agent, ClassroomSpriteState state) {
  const std::string who = lower_copy(agent);
  return (who.empty() ? std::string("default") : who) + "_" + classroom_sprite_state_name(state);
}

std::string classroom_sprite_filename(const std::string& agent, ClassroomSpriteState state) {
  return classroom_sprite_key(agent, state) + ".svg";
}

std::string trim_classroom_speech(const std::string& text, std::size_t max_lines) {
  if (text.empty() || max_lines == 0) return {};
  std::vector<std::string> lines;
  std::string current;
  bool truncated = false;
  for (std::size_t i = 0; i < text.size(); ++i) {
    const char c = text[i];
    if (c == '\r') continue;
    if (c == '\n') {
      lines.push_back(current);
      current.clear();
      if (lines.size() >= max_lines) {
        truncated = i + 1 < text.size();
        break;
      }
    } else {
      current.push_back(c);
    }
  }
  if (lines.size() < max_lines) lines.push_back(current);
  std::ostringstream oss;
  for (std::size_t i = 0; i < lines.size(); ++i) {
    if (i > 0) oss << '\n';
    oss << lines[i];
  }
  std::string out = oss.str();
  if (truncated) out += "…";
  return out;
}

std::string format_classroom_age(int64_t age_seconds) {
  if (age_seconds < 0) return "unknown";
  if (age_seconds < 60) return std::to_string(age_seconds) + "s ago";
  if (age_seconds < 3600) return std::to_string(age_seconds / 60) + "m ago";
  if (age_seconds < 86400) return std::to_string(age_seconds / 3600) + "h ago";
  return std::to_string(age_seconds / 86400) + "d ago";
}

std::string classroom_room_title(const std::string& worktree) {
  if (worktree.empty()) return "(no worktree)";
  const auto slash = worktree.find_last_of("/\\");
  if (slash == std::string::npos || slash + 1 >= worktree.size()) return worktree;
  return worktree.substr(slash + 1);
}

std::vector<ClassroomRoom> compute_classroom_rooms(const AgentTracesSnapshot& snap, int64_t now_unix) {
  std::map<std::string, TraceSessionRow> latest;
  for (const auto& session : snap.sessions) {
    const std::string key = lower_copy(session.agent);
    if (key.empty()) continue;
    const auto it = latest.find(key);
    if (it == latest.end() || session_newer(session, it->second)) latest[key] = session;
  }

  std::map<std::string, ClassroomRoom> rooms;
  for (const auto& [agent, session] : latest) {
    ClassroomDesk desk;
    desk.tile = tile_from_session(session);
    desk.model = session.model;
    desk.last_event_at = session.last_event_at;
    desk.max_severity = session.max_severity.empty() ? "CLEAN" : session.max_severity;
    desk.speech = trim_classroom_speech(session.latest_output);
    desk.has_context_fill = session.has_context_fill;
    desk.context_fill = session.context_fill;
    desk.flagged = upper_copy(desk.max_severity) != "CLEAN";

    const std::string stamp =
        !session.last_event_at.empty() ? session.last_event_at : session.started_at;
    if (const auto ts = parse_iso8601_utc(stamp)) {
      desk.age_seconds = now_unix - *ts;
      if (desk.age_seconds < 0) desk.age_seconds = 0;
    }
    desk.activity = classroom_activity_for_age(desk.age_seconds);
    desk.sprite_state = classroom_sprite_state(desk.activity, desk.max_severity);
    desk.sprite_key = classroom_sprite_key(agent, desk.sprite_state);
    desk.age_label = format_classroom_age(desk.age_seconds);

    const std::string room_key = session.worktree.empty() ? std::string() : session.worktree;
    auto& room = rooms[room_key];
    if (room.desks.empty()) {
      room.worktree = session.worktree;
      room.title = classroom_room_title(session.worktree);
    }
    room.desks.push_back(std::move(desk));
  }

  std::vector<ClassroomRoom> out;
  out.reserve(rooms.size());
  for (auto& [_, room] : rooms) {
    std::sort(room.desks.begin(), room.desks.end(), [](const ClassroomDesk& a, const ClassroomDesk& b) {
      return a.tile.agent < b.tile.agent;
    });
    out.push_back(std::move(room));
  }
  std::sort(out.begin(), out.end(), [](const ClassroomRoom& a, const ClassroomRoom& b) {
    return a.title < b.title;
  });
  return out;
}

std::size_t classroom_desk_count(const std::vector<ClassroomRoom>& rooms) {
  std::size_t n = 0;
  for (const auto& room : rooms) n += room.desks.size();
  return n;
}

}  // namespace rp::dashboard::telemetry
