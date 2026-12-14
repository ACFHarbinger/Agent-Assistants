#pragma once

// Qt-free model for the Atlas "Timeline" drawer tab: the backstory order in the lore bible,
// as GET /lore/timeline reports it. The source states only a partial order, so the three
// groups stay apart and nothing here sorts events across them.

#include <string>
#include <string_view>
#include <vector>

namespace rp::dashboard::atlas_shell {

// kSpine: numbered, in order. kRelative: placed only before or after another event.
// kUnplaced: the source gives no order.
enum class TimelineGroup { kSpine, kRelative, kUnplaced };

struct TimelineEvent {
  std::string id;
  TimelineGroup group = TimelineGroup::kSpine;
  int number = 0;       // 1-based position, spine only
  std::string text;     // Markdown marks removed
  std::string file;     // Repo-relative path
  std::string anchor;   // Section anchor
  int line = 0;         // 1-based source line
  std::vector<std::string> entity_ids;
  std::vector<std::string> placements;  // "before <event>" / "after <event>"
};

struct LoreTimeline {
  std::vector<TimelineEvent> events;  // spine, then relative, then unplaced
};

bool parse_lore_timeline_json(std::string_view json_text, LoreTimeline& out, std::string* error_out = nullptr);

// Events whose text, id or entity ids contain `query` (case-insensitive); all for an empty one.
std::vector<TimelineEvent> filter_timeline(const LoreTimeline& timeline, std::string_view query);

// The first words of an event, for naming it from another event.
std::string timeline_title(std::string_view text);

std::string format_timeline_fetch_error(int http_status, std::string_view transport_error,
                                        std::string_view response_body);

}  // namespace rp::dashboard::atlas_shell
