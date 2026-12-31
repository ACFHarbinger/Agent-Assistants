#pragma once

// Qt-free Classroom view model for Agent Traces: rooms by repo derived from the
// session worktree, one desk per agent's latest session, working/free/quiet from
// last-event age, speech trim, and sprite keys. Reuses AgentTracesSnapshot and
// PinnedWatchTile.

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "agent_traces_model.hpp"

namespace rp::dashboard::telemetry {

inline constexpr int64_t kClassroomWorkingMaxAgeSec = 5 * 60;
inline constexpr int64_t kClassroomFreeMaxAgeSec = 60 * 60;
inline constexpr std::size_t kClassroomSpeechMaxLines = 2;
inline constexpr std::size_t kClassroomSpeechMaxCharsPerLine = 42;
inline constexpr int kClassroomSessionsPageLimit = 100;
inline constexpr int kClassroomEventsPageLimit = 1000;
inline constexpr int kClassroomEventsMaxLimit = 5000;

enum class ClassroomActivity { Working, Free, Quiet };
enum class ClassroomSpriteState { Working, Free, Quiet, Flagged };

struct ClassroomDesk {
  PinnedWatchTile tile;
  std::string model;
  std::string last_event_at;
  std::string max_severity = "CLEAN";
  std::string speech;
  std::string age_label;
  std::string sprite_key;
  ClassroomActivity activity = ClassroomActivity::Quiet;
  ClassroomSpriteState sprite_state = ClassroomSpriteState::Quiet;
  bool flagged = false;
  bool has_context_fill = false;
  double context_fill = 0.0;
  int64_t age_seconds = -1;
};

struct ClassroomRoom {
  std::string worktree;
  std::string title;
  std::vector<ClassroomDesk> desks;
};

const char* classroom_activity_name(ClassroomActivity activity);
const char* classroom_sprite_state_name(ClassroomSpriteState state);

std::optional<int64_t> parse_iso8601_utc(const std::string& iso);
int64_t classroom_now_unix();
ClassroomActivity classroom_activity_for_age(int64_t age_seconds);
ClassroomSpriteState classroom_sprite_state(ClassroomActivity activity, const std::string& max_severity);
std::string classroom_sprite_key(const std::string& agent, ClassroomSpriteState state);
std::string classroom_sprite_filename(const std::string& agent, ClassroomSpriteState state);
std::string trim_classroom_speech(const std::string& text,
                                  std::size_t max_lines = kClassroomSpeechMaxLines);
std::string format_classroom_age(int64_t age_seconds);
std::string classroom_repo_path(const std::string& worktree);
std::string classroom_room_title(const std::string& worktree);
std::string classroom_session_stamp(const TraceSessionRow& row);
int classroom_events_fetch_limit(int64_t event_count);
int classroom_events_fetch_offset(int64_t event_count);
int classroom_events_previous_offset(int offset, int limit);
std::vector<std::string> classroom_latest_session_ids(const AgentTracesSnapshot& snap);
std::string newest_trace_event_ts(const json_lite::Value& events_root);
bool fill_missing_last_event_at(TraceSessionRow& row, const std::string& ts);
bool apply_events_last_event_at(AgentTracesSnapshot& snap, const json_lite::Value& events_root,
                                const std::string& session_id = {});

std::vector<ClassroomRoom> compute_classroom_rooms(const AgentTracesSnapshot& snap, int64_t now_unix);
std::size_t classroom_desk_count(const std::vector<ClassroomRoom>& rooms);

}  // namespace rp::dashboard::telemetry
