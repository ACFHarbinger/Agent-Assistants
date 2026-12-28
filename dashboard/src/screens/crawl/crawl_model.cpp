#include "crawl_model.hpp"

#include <sstream>
#include <utility>

#include "screens/search/search_model.hpp"

namespace rp::dashboard::crawl {

TagQueryDraft empty_query_draft() { return TagQueryDraft{}; }

json_lite::Value query_to_json(const TagQueryDraft& q) {
  auto str_list = [](const std::vector<std::string>& in) {
    std::vector<json_lite::Value> out;
    for (const auto& s : in) out.push_back(json_lite::Value::string(s));
    return json_lite::Value::array(std::move(out));
  };
  std::vector<json_lite::Value> or_list;
  for (const auto& group : q.include_or) or_list.push_back(str_list(group));
  std::vector<std::pair<std::string, json_lite::Value>> fields = {
      {"include", str_list(q.include)},
      {"include_or", json_lite::Value::array(std::move(or_list))},
      {"exclude", str_list(q.exclude)},
      {"min_site_score",
       q.min_site_score ? json_lite::Value::number(*q.min_site_score) : json_lite::Value::null()},
      {"rating", q.rating ? json_lite::Value::string(*q.rating) : json_lite::Value::null()},
      {"source", q.source ? json_lite::Value::string(*q.source) : json_lite::Value::null()},
      {"artist", q.artist ? json_lite::Value::string(*q.artist) : json_lite::Value::null()},
  };
  return json_lite::Value::object(std::move(fields));
}

bool query_from_json(const json_lite::Value& v, TagQueryDraft& out) {
  if (!v.is_object()) return false;
  out = TagQueryDraft{};
  auto read_list = [](const json_lite::Value* a, std::vector<std::string>& dst) {
    if (a && a->is_array()) {
      for (const auto& item : a->arr_val) {
        if (item.is_string()) dst.push_back(item.str_val);
      }
    }
  };
  read_list(v.find("include"), out.include);
  read_list(v.find("exclude"), out.exclude);
  if (const auto* ors = v.find("include_or")) {
    if (ors->is_array()) {
      for (const auto& group : ors->arr_val) {
        std::vector<std::string> g;
        read_list(&group, g);
        out.include_or.push_back(std::move(g));
      }
    }
  }
  if (const auto* m = v.find("min_site_score")) {
    if (m->is_number()) {
      out.min_site_score = m->type == json_lite::Value::Type::Int
                               ? static_cast<double>(m->int_val)
                               : m->double_val;
    }
  }
  out.rating = v.opt_string("rating");
  out.source = v.opt_string("source");
  out.artist = v.opt_string("artist");
  return true;
}

std::vector<std::string> split_tags(const std::string& raw) {
  std::vector<std::string> out;
  std::string cur;
  for (char c : raw) {
    if (c == ',' || c == ' ' || c == '\t' || c == '\n') {
      if (!cur.empty()) {
        out.push_back(cur);
        cur.clear();
      }
    } else {
      cur.push_back(c);
    }
  }
  if (!cur.empty()) out.push_back(cur);
  return out;
}

DashboardRole parse_session_role(const json_lite::Value& root, DashboardRole fallback) {
  if (!root.is_object()) return fallback;
  std::string role = root.string_or("role");
  if (role.empty()) {
    if (const auto* session = root.find("session"); session != nullptr && session->is_object()) {
      if (const auto* account = session->find("account"); account != nullptr) {
        if (account->is_string()) role = account->str_val;
        else if (account->is_object()) role = account->string_or("role");
      }
    }
  }
  if (role == "overseer") return DashboardRole::Overseer;
  if (role == "partner") return DashboardRole::Partner;
  return fallback;
}

json_lite::Value build_enqueue_payload(const std::string& source,
                                       const TagQueryDraft& query,
                                       bool dry_run,
                                       const std::string& output_dir,
                                       int max_items) {
  std::vector<std::pair<std::string, json_lite::Value>> payload = {
      {"source", json_lite::Value::string(source)},
      {"query", query_to_json(query)},
      {"dry_run", json_lite::Value::boolean(dry_run)},
      {"max_items", json_lite::Value::integer(max_items)},
  };
  const auto first = output_dir.find_first_not_of(" \t\r\n");
  if (first != std::string::npos) {
    const auto last = output_dir.find_last_not_of(" \t\r\n");
    payload.emplace_back("output_dir",
                         json_lite::Value::string(output_dir.substr(first, last - first + 1)));
  }
  return json_lite::Value::object({
      {"kind", json_lite::Value::string("crawl")},
      {"payload", json_lite::Value::object(std::move(payload))},
      {"confirm", json_lite::Value::boolean(!dry_run)},
  });
}

json_lite::Value build_preview_payload(const std::string& source, const TagQueryDraft& query) {
  return json_lite::Value::object({
      {"source", json_lite::Value::string(source)},
      {"query", query_to_json(query)},
  });
}

bool describe_preview(const std::string& body, const std::string& source,
                      const TagQueryDraft& query, PreviewView& out) {
  search::PreviewResponse reply;
  // The parser takes any JSON object; a real reply names the source it compiled for.
  if (!search::parse_preview_response(body, reply) || reply.compiled.source != source) return false;
  PreviewView view;

  const auto keep_locked = [&view](const std::vector<search::LockedChip>& chips, bool include) {
    for (const search::LockedChip& chip : chips) {
      query_chips::ChipView item{chip.tag, chip.badge, chip.locked, chip.reason, chip.removable};
      if (item.tag.empty() || !query_chips::chip_is_permanent(item)) continue;
      if (include) item.reason = item.reason.empty() ? "always included" : "always included: " + item.reason;
      view.locked.push_back(std::move(item));
    }
  };
  keep_locked(reply.effective.locked_includes, true);
  keep_locked(reply.effective.locked_excludes, false);

  view.count_line = "Local catalog matches: ";
  if (reply.preview_scope_catalog) {
    view.count_line += std::to_string(reply.preview_count) +
                       ". This counts images already in the local catalog, from every source; the site "
                       "was not asked.";
    if (!query.rating) view.count_line += " It includes every rating.";
  } else {
    view.count_line += "not reported.";
  }

  view.sent = reply.compiled.sent;
  if (view.sent.empty()) view.sent = view.locked.empty() ? "not reported" : "(empty)";
  if (reply.compiled.tag_slots > 0) {
    view.slots_line = "Tag slots for this source: " + std::to_string(reply.compiled.tag_slots) + ".";
  }
  if (reply.compiled.count_upper_bound_only) {
    if (!view.slots_line.empty()) view.slots_line += " ";
    view.slots_line += "The rest of the query does not fit, so the site can list posts that the "
                       "crawl then skips.";
  }

  // pipeline/src/job_worker.py passes crawl_cli.DEFAULT_RATINGS when the job names no rating.
  if (!query.rating) {
    view.rating_line = "Rating is blank: the crawl keeps only general and sensitive posts. The site "
                       "is not told this.";
  }

  size_t locked_clauses = 0;
  for (const search::ClientSideClause& clause : reply.compiled.client_side) {
    if (clause.locked || query_chips::badge_is_permanent(clause.badge)) {
      ++locked_clauses;
    } else {
      view.client_side.push_back(clause.text + " (" + clause.kind + ")");
    }
  }
  if (locked_clauses > 0) {
    view.client_side.push_back(std::to_string(locked_clauses) +
                               (locked_clauses == 1 ? " locked rule" : " locked rules") +
                               " from the list above");
  }
  // Locked rules always apply on this side, so a reply that lists none is not "(none)".
  if (view.client_side.empty()) view.client_side.emplace_back(view.locked.empty() ? "not reported" : "(none)");
  view.checks = reply.compiled.post_download_checks;
  out = std::move(view);
  return true;
}

namespace {

// "banned_tag_hits: 3, not a still image: 1" from the worker's skip_reasons.
std::string describe_skips(const json_lite::Value& result) {
  const json_lite::Value* reasons = result.find("skip_reasons");
  if (reasons == nullptr || !reasons->is_object()) return {};
  std::string out;
  for (const auto& [key, count] : reasons->obj_val) {
    if (!count.is_number()) continue;
    std::string label = key;
    if (label == "banned_tag_hits") label = "banned-tag filter";
    if (label.rfind("job: ", 0) == 0) label.erase(0, 5);
    if (!out.empty()) out += ", ";
    out += label + ": " + std::to_string(count.int_val);
  }
  return out;
}

// " Ratings used: general, sensitive." from the worker's rating letters; empty when it sent none.
std::string describe_ratings(const json_lite::Value& result) {
  const json_lite::Value* ratings = result.find("ratings");
  if (ratings == nullptr || !ratings->is_array()) return {};
  std::string names;
  for (const auto& item : ratings->arr_val) {
    if (!item.is_string()) continue;
    std::string name = item.str_val;
    if (name == "g") name = "general";
    if (name == "s") name = "sensitive";
    if (name == "q") name = "questionable";
    if (name == "e") name = "explicit";
    if (!names.empty()) names += ", ";
    names += name;
  }
  return " Ratings used: " + (names.empty() ? std::string("none") : names) + ".";
}

JobView describe_result(const json_lite::Value& job) {
  const json_lite::Value* result = job.find("result");
  if (result == nullptr || !result->is_object()) {
    return {true, true,
            "The crawl job ended without a result. Check the control server log."};
  }
  if (result->bool_or("stub")) {
    return {true, true,
            "The crawler did not run: the pipeline worker answered with a placeholder. "
            "This Project Rogue Play checkout has no crawl support in its job worker; "
            "update it and queue the crawl again. Nothing was downloaded."};
  }
  if (!result->opt_int("posts_seen")) {
    return {true, true, "The crawl job ended with a result this dashboard cannot read."};
  }
  const int64_t seen = result->int_or("posts_seen");
  const int64_t accepted = result->int_or("accepted");
  const int64_t skipped = result->int_or("skipped");
  const bool dry = result->string_or("mode") == "dry-run";
  const std::string ratings = describe_ratings(*result);
  if (seen == 0) {
    return {true, true,
            "The site returned no posts for this query. Check how the tags are spelled; "
            "the permanent exclude filters are always part of the query. "
            "Nothing was downloaded." +
                ratings};
  }
  const std::string reasons = describe_skips(*result);
  const std::string checked = std::to_string(seen) + (seen == 1 ? " post" : " posts");
  const json_lite::Value* by_reason = result->find("skip_reasons");
  if (accepted == 0 && skipped > 0 && by_reason != nullptr &&
      by_reason->int_or("job: already archived") == skipped) {
    return {true, false,
            "Nothing new to download: all " + checked + " checked are already saved in " +
                result->string_or("target", "the archive folder") + "." + ratings};
  }
  if (accepted == 0) {
    std::string text = "No files to download: all " + checked + " checked were skipped";
    text += reasons.empty() ? "." : " (" + reasons + ").";
    text += " The filters decide what is skipped; nothing was downloaded.";
    return {true, true, text + ratings};
  }
  std::string text;
  if (dry) {
    text = "Dry run finished: " + std::to_string(accepted) + " of " + checked +
           " checked would be downloaded. Nothing was downloaded or written; "
           "untick Dry run to download them.";
  } else {
    const int64_t files = result->int_or("downloaded", accepted);
    text = "Crawl finished: " + std::to_string(files) + (files == 1 ? " file" : " files") +
           " saved to " + result->string_or("target", "the archive folder") + ". " + checked +
           " checked.";
  }
  if (skipped > 0) {
    text += " Skipped " + std::to_string(skipped);
    text += reasons.empty() ? "." : " (" + reasons + ").";
  }
  return {true, false, text + ratings};
}

}  // namespace

JobView describe_job(const json_lite::Value& job, int64_t waited_seconds,
                     int64_t queued_warn_seconds) {
  const std::string state = job.string_or("state");
  const std::string error = job.string_or("error");
  if (state == "succeeded") return describe_result(job);
  if (state == "failed") {
    return {true, true,
            "Crawl failed: " +
                (error.empty() ? std::string("the worker gave no reason. Check the control server log.")
                               : error)};
  }
  if (state == "interrupted") {
    return {true, true,
            "Crawl was interrupted" + (error.empty() ? std::string(".") : ": " + error)};
  }
  if (state == "cancelled") return {true, false, "Crawl was cancelled."};
  if (state == "cancelling") return {false, false, "Cancelling the crawl…"};
  if (state == "queued") {
    const bool late = waited_seconds >= queued_warn_seconds;
    if (!error.empty()) return {false, late, "The crawl has not started yet: " + error};
    if (!late) return {false, false, "Waiting for the crawler to start…"};
    return {false, true,
            "The crawl has been queued for " + std::to_string(waited_seconds) +
                " s and no worker has picked it up. Nothing has been downloaded yet. Other jobs "
                "may be holding the worker slots, or the control server is not running jobs; "
                "check the Job Queue screen. Still waiting…"};
  }
  if (state == "running") {
    const std::string status = job.string_or("status_text");
    return {false, false, status.empty() ? std::string("Crawling…") : "Crawling: " + status};
  }
  return {true, true, "The control server reported a job state this dashboard does not know."};
}

}  // namespace rp::dashboard::crawl
