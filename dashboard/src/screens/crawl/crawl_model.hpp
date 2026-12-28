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
#include "ui/data/query_chips.hpp"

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

// GET /health -> role. Overseer only when the reply names overseer; a missing or
// failed lookup uses `fallback`, which defaults to Partner.
DashboardRole parse_session_role(const json_lite::Value& root,
                                 DashboardRole fallback = DashboardRole::Partner);

// POST /jobs/pipeline body for a crawl. confirm = !dry_run (overseer-only live).
// A blank output_dir is left out, so the pipeline keeps its own archive folder.
json_lite::Value build_enqueue_payload(const std::string& source,
                                       const TagQueryDraft& query,
                                       bool dry_run,
                                       const std::string& output_dir = {},
                                       int max_items = 100);

// POST /pipeline/query/preview body: the source and query of build_enqueue_payload.
json_lite::Value build_preview_payload(const std::string& source, const TagQueryDraft& query);

// What the tab shows for one preview reply.
struct PreviewView {
  // The rules nobody can remove, in the server's order. Job chips are left out: the server
  // respells tags, and the Exclude field already has them as typed.
  std::vector<query_chips::ChipView> locked;
  std::string count_line;
  std::string sent;
  std::string slots_line;
  // What the crawler does to a blank rating, which the reply does not mention; else empty.
  std::string rating_line;
  std::vector<std::string> client_side;  // the draft's own clauses, then a count of locked ones
  std::vector<std::string> checks;
};

// Reads a reply to a preview of `source` and `query`. False when it is not one.
bool describe_preview(const std::string& body, const std::string& source,
                      const TagQueryDraft& query, PreviewView& out);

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
