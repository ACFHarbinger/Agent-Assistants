#include "screens/atlas/shell/atlas_changes_model_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_changes_model;

namespace {

void append_json_escaped(std::string& out, std::string_view sv) {
  out.push_back('"');
  for (unsigned char c : sv) {
    switch (c) {
      case '"':
        out += "\\\"";
        break;
      case '\\':
        out += "\\\\";
        break;
      case '\b':
        out += "\\b";
        break;
      case '\f':
        out += "\\f";
        break;
      case '\n':
        out += "\\n";
        break;
      case '\r':
        out += "\\r";
        break;
      case '\t':
        out += "\\t";
        break;
      default:
        if (c < 0x20) {
          char buf[7];
          std::snprintf(buf, sizeof(buf), "\\u%04x", static_cast<unsigned>(c));
          out += buf;
        } else {
          out.push_back(static_cast<char>(c));
        }
        break;
    }
  }
  out.push_back('"');
}

}  // namespace

std::string serialize_changes_for_map_highlight_json(
    const LoreRecentChangesFeed& feed,
    const std::vector<LoreChangeEntry>& filtered_entries,
    const ChangesFilterOptions& opts) {
  const std::string want_entity = to_lower(trim(opts.entity_id));
  const std::string want_kind = to_lower(trim(opts.entity_kind));

  std::string out;
  out.reserve(256 + filtered_entries.size() * 256);
  out += "{\"since\":";
  append_json_escaped(out, feed.since);
  out += ",\"head\":";
  append_json_escaped(out, feed.head);
  out += ",\"changes\":[";

  for (size_t i = 0; i < filtered_entries.size(); ++i) {
    const auto& e = filtered_entries[i];
    if (i > 0) out.push_back(',');
    out += "{\"commit\":";
    append_json_escaped(out, e.commit);
    out += ",\"date\":";
    append_json_escaped(out, e.date);
    out += ",\"author\":";
    append_json_escaped(out, e.author);
    out += ",\"subject\":";
    append_json_escaped(out, e.subject);

    out += ",\"files\":[";
    for (size_t fi = 0; fi < e.files.size(); ++fi) {
      if (fi > 0) out.push_back(',');
      append_json_escaped(out, e.files[fi]);
    }
    out += "],\"entities\":[";

    bool first_ent = true;
    for (const auto& ref : e.entities) {
      if (!want_entity.empty()) {
        if (to_lower(trim(ref.id)) != want_entity) continue;
        if (!want_kind.empty() && to_lower(trim(ref.kind)) != want_kind) continue;
      }
      if (!first_ent) out.push_back(',');
      first_ent = false;
      out += "{\"id\":";
      append_json_escaped(out, ref.id);
      out += ",\"kind\":";
      append_json_escaped(out, ref.kind);
      out.push_back('}');
    }
    out += "]}";
  }

  out += "]}";
  return out;
}

std::string format_changes_highlight_label(std::string_view since_label,
                                           const ChangesFilterOptions& opts,
                                           std::string_view entity_display_label) {
  std::string base = trim(since_label);
  if (base.empty()) base = "HEAD~20";

  std::vector<std::string> parts;
  const std::string eid = trim(opts.entity_id);
  if (!eid.empty()) {
    const std::string disp = trim(entity_display_label);
    parts.push_back(disp.empty() ? eid : disp);
  }
  if (opts.file_category != ChangeFileCategory::All) {
    parts.push_back(change_file_category_label(opts.file_category));
  }
  const std::string auth = trim(opts.author);
  if (!auth.empty()) {
    parts.push_back(auth);
  }

  for (const auto& p : parts) {
    base += " · " + p;
  }
  return base;
}

std::string format_short_sha(std::string_view sha) {
  const std::string s = trim(sha);
  if (s.empty()) return "?";
  return s.size() > 8 ? s.substr(0, 8) : s;
}

std::string format_commit_date_short(std::string_view iso_date) {
  const std::string s = trim(iso_date);
  if (s.empty()) return "?";
  // "2026-11-28T16:43:37+00:00" -> "2026-11-28 16:43"
  if (s.size() >= 16 && (s[10] == 'T' || s[10] == ' ')) {
    return s.substr(0, 10) + " " + s.substr(11, 5);
  }
  if (s.size() >= 10) return s.substr(0, 10);
  return s;
}

std::string format_last_changed_summary(const LoreCommitInfo& commit, size_t max_subject_chars) {
  const std::string dt = format_commit_date_short(commit.date);
  const std::string author = commit.author.empty() ? "?" : commit.author;
  std::string subj = trim(commit.subject);
  if (subj.empty()) {
    subj = "?";
  } else if (max_subject_chars >= 8 && subj.size() > max_subject_chars) {
    subj = subj.substr(0, max_subject_chars - 1) + "…";
  }
  return dt + " · " + author + " — " + subj;
}

std::string format_changes_fetch_error(int http_status, std::string_view transport_error,
                                       std::string_view response_body,
                                       std::string_view since_label) {
  if (http_status == 0) {
    std::string msg = "Control server unreachable while fetching /lore/changes";
    if (!transport_error.empty()) msg += " (" + std::string(transport_error) + ")";
    return msg + ".";
  }
  std::string detail;
  if (!response_body.empty()) {
    JsonValue body;
    std::string parse_err;
    if (JsonParser(response_body).parse(body, &parse_err) && body.is_object()) {
      detail = body.str_or("error");
    }
  }
  if (http_status == 400) {
    std::string msg = "Invalid revision";
    if (!since_label.empty()) msg += " '" + std::string(since_label) + "'";
    if (!detail.empty()) msg += ": " + detail;
    return msg;
  }
  std::string msg = "Lore change feed failed (HTTP " + std::to_string(http_status) + ")";
  if (!detail.empty()) {
    msg += ": " + detail;
  } else if (!transport_error.empty()) {
    msg += ": " + std::string(transport_error);
  }
  return msg;
}

}  // namespace rp::dashboard::atlas_shell
