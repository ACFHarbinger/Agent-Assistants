#pragma once

// Qt-free core for the native Crawl screen (#230), ported from
// dashboard/src/screens/Crawl.tsx + dashboard/src/pipelineQueryTypes.ts:
// the TagQueryDraft shape, the POST /jobs/pipeline crawl payload, and the
// GET /session role used to gate live crawls (partners stay dry-run).

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::crawl {

struct TagQueryDraft {
  std::vector<std::string> include;
  std::vector<std::vector<std::string>> include_or;
  std::vector<std::string> exclude;
  std::optional<double> min_site_score;
  std::optional<std::string> rating;
  std::optional<std::string> source;
  std::optional<std::string> artist;
};

TagQueryDraft empty_query_draft();

// Serializes the draft the way the dashboard's emptyQueryDraft posts it
// (null for unset optionals, [] for empty lists).
json_lite::Value query_to_json(const TagQueryDraft& q);

// Parses a query draft from JSON (used by saved presets).
bool query_from_json(const json_lite::Value& v, TagQueryDraft& out);

// Splits a comma/space separated line edit into tags ("a, b  c" -> {a,b,c}).
std::vector<std::string> split_tags(const std::string& raw);

enum class DashboardRole { Overseer, Partner };

// GET /session -> role (defaults to overseer when the call fails, per the web UI).
DashboardRole parse_session_role(const json_lite::Value& root, DashboardRole fallback = DashboardRole::Overseer);

// POST /jobs/pipeline body for a crawl. confirm = !dry_run (overseer-only live).
// A blank output_dir is left out, so the pipeline keeps its own archive folder.
json_lite::Value build_enqueue_payload(const std::string& source,
                                       const TagQueryDraft& query,
                                       bool dry_run,
                                       const std::string& output_dir = {},
                                       int max_items = 100);

// What the tab shows for one GET /jobs/pipeline/{id} row.
struct JobView {
  bool terminal = false;  // nothing more will happen; stop polling
  bool problem = false;   // show as an error: the crawl failed or produced nothing
  std::string text;
};

// A job still queued after this long is shown as a problem, and polling goes on.
inline constexpr int64_t kQueuedWarnSeconds = 20;

JobView describe_job(const json_lite::Value& job, int64_t waited_seconds = 0,
                     int64_t queued_warn_seconds = kQueuedWarnSeconds);

}  // namespace rp::dashboard::crawl
