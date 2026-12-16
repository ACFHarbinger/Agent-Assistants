// Internal helpers shared by the atlas_completeness_model*.cpp files.
#pragma once

#include "screens/atlas/shell/atlas_completeness_model.hpp"

#include <algorithm>
#include <cctype>
#include <set>

namespace rp::dashboard::atlas_shell {

namespace detail_atlas_completeness_model {

inline constexpr const char* kWorldMapFile = "game/data/world_map/world_map.json";
inline constexpr const char* kLoreBibleFile = "docs/design/bibles/lore_bible.md";
inline constexpr const char* kSection7Anchor = "#7-relationship-map";

inline std::string to_lower(std::string_view text) {
  std::string out(text);
  for (char& ch : out) {
    ch = static_cast<char>(std::tolower(static_cast<unsigned char>(ch)));
  }
  return out;
}

inline bool is_text_openable_path(std::string_view path) {
  if (path.empty()) return false;
  const std::string lower = to_lower(path);
  auto ends_with = [&](std::string_view suf) {
    return lower.size() >= suf.size() &&
           lower.compare(lower.size() - suf.size(), suf.size(), suf) == 0;
  };
  return ends_with(".md") || ends_with(".json") || ends_with(".txt") || ends_with(".yml") ||
         ends_with(".yaml");
}

inline std::string short_source_cite(const SourceRef& ref) {
  if (!ref.file.empty()) {
    std::string out = concordance_file_basename(ref.file);
    if (!ref.anchor.empty()) {
      out += ref.anchor;
    } else if (ref.line > 0) {
      out += ":" + std::to_string(ref.line);
    }
    return out;
  }
  if (!ref.raw_text.empty()) return ref.raw_text;
  return "?";
}

inline void attach_source(CompletenessItem& item, const SourceRef& ref) {
  if (is_text_openable_path(ref.file)) {
    item.open_file = ref.file;
    item.open_anchor = ref.anchor;
    item.open_line = ref.line;
  }
}

inline void attach_file(CompletenessItem& item, std::string file, std::string anchor = {}, int line = 0) {
  if (is_text_openable_path(file)) {
    item.open_file = std::move(file);
    item.open_anchor = std::move(anchor);
    item.open_line = line;
  }
}

inline void finalize_counts(EntityCompleteness& out) {
  out.present_count = 0;
  out.missing_count = 0;
  out.applicable_count = 0;
  out.pending_count = 0;
  out.missing_labels.clear();
  for (const auto& item : out.items) {
    switch (item.status) {
      case CompletenessStatus::Present:
        ++out.present_count;
        ++out.applicable_count;
        break;
      case CompletenessStatus::Missing:
        ++out.missing_count;
        ++out.applicable_count;
        out.missing_labels.push_back(item.label);
        break;
      case CompletenessStatus::Pending:
        ++out.pending_count;
        break;
      case CompletenessStatus::NotApplicable:
        break;
    }
  }
}

inline CompletenessItem eval_section7_edges(const AtlasIndex& idx, std::string_view entity_id,
                                     bool applicable) {
  CompletenessItem item;
  item.id = CompletenessItemId::Section7Edges;
  item.label = "§7 edges";
  if (!applicable) {
    item.status = CompletenessStatus::NotApplicable;
    item.detail = "Not applicable";
    return item;
  }

  const auto edges = edges_for_entity(idx, entity_id);
  if (!edges.empty()) {
    item.status = CompletenessStatus::Present;
    item.detail = std::to_string(edges.size()) +
                  (edges.size() == 1 ? " §7 edge" : " §7 edges");
    if (!edges[0]->source.file.empty()) {
      attach_source(item, edges[0]->source);
    } else {
      attach_file(item, kLoreBibleFile, kSection7Anchor, 0);
    }
  } else {
    item.status = CompletenessStatus::Missing;
    item.detail = "No §7 relationship edges";
    attach_file(item, kLoreBibleFile, kSection7Anchor, 0);
  }
  return item;
}

inline CompletenessItem eval_open_questions(const CompletenessFeeds& feeds, std::string_view entity_id,
                                     std::string_view display_name, std::string_view kind_hint) {
  CompletenessItem item;
  item.id = CompletenessItemId::OpenQuestions;
  item.label = "Open questions";
  if (!feeds.open_questions_loaded || !feeds.open_questions) {
    item.status = CompletenessStatus::Pending;
    item.detail = "Loading /lore/open-questions…";
    return item;
  }

  const EntityOpenQuestionsSummary sum =
      summarize_entity_open_questions(*feeds.open_questions, entity_id, display_name, kind_hint);
  if (sum.count == 0) {
    item.status = CompletenessStatus::Present;
    item.detail = "0 open questions";
    return item;
  }

  item.status = CompletenessStatus::Missing;
  std::string det = std::to_string(sum.count) +
                    (sum.count == 1 ? " open question" : " open questions");
  if (!sum.oldest_date.empty() && !feeds.ref_date_iso.empty()) {
    const std::string age = format_question_age(sum.oldest_date, feeds.ref_date_iso);
    if (!age.empty() && age != "?") det += " (oldest " + age + ")";
  }
  item.detail = std::move(det);

  // Link Open Source to the first matching open question with a real repo file.
  for (const auto& grp : feeds.open_questions->groups) {
    if (!open_question_group_matches_entity(grp, entity_id, display_name)) continue;
    for (const auto& q : grp.questions) {
      if (is_text_openable_path(q.file)) {
        attach_file(item, q.file, q.anchor, q.line);
        return item;
      }
    }
  }
  return item;
}

inline CompletenessItem eval_doc_mentions(const CompletenessFeeds& feeds, std::string_view entity_id,
                                   std::string_view group_hint) {
  CompletenessItem item;
  item.id = CompletenessItemId::DocMentions;
  item.label = "Doc mentions";
  if (!feeds.concordance_loaded || !feeds.concordance) {
    item.status = CompletenessStatus::Pending;
    item.detail = "Loading /lore/concordance…";
    return item;
  }

  const ConcordanceEntityMentions m =
      collect_entity_mentions(*feeds.concordance, entity_id, group_hint);
  if (m.total_occurrences > 0) {
    item.status = CompletenessStatus::Present;
    item.detail = std::to_string(m.total_occurrences) +
                  (m.total_occurrences == 1 ? " mention in " : " mentions in ") +
                  std::to_string(m.file_groups.size()) +
                  (m.file_groups.size() == 1 ? " doc" : " docs");
    if (!m.file_groups.empty() && !m.file_groups[0].occurrences.empty()) {
      const auto& first = m.file_groups[0].occurrences[0];
      attach_file(item, first.file, first.anchor, first.line);
    }
  } else {
    item.status = CompletenessStatus::Missing;
    item.detail = "0 doc mentions in concordance";
  }
  return item;
}

inline CompletenessItem eval_broken_doc_links(const CompletenessFeeds& feeds, std::string_view entity_id,
                                       std::string_view group_hint,
                                       const std::vector<std::string>& extra_files) {
  CompletenessItem item;
  item.id = CompletenessItemId::BrokenDocLinks;
  item.label = "Broken doc links";
  if (!feeds.docs_health_loaded || !feeds.docs_health || !feeds.concordance_loaded ||
      !feeds.concordance) {
    item.status = CompletenessStatus::Pending;
    item.detail = "Loading /lore/docs-links…";
    return item;
  }

  std::set<std::string> files_set;
  for (const auto& f : mentioned_files_for_entity(*feeds.concordance, entity_id, group_hint)) {
    if (!f.empty()) files_set.insert(f);
  }
  for (const auto& f : extra_files) {
    if (!f.empty()) files_set.insert(f);
  }

  if (files_set.empty()) {
    item.status = CompletenessStatus::Present;
    item.detail = "0 broken doc links";
    return item;
  }

  DocsHealthFilter filter;
  filter.include_archive = false;
  filter.filter_by_files = true;
  filter.allowed_files.assign(files_set.begin(), files_set.end());
  const DocsHealthView view = build_docs_health_view(*feeds.docs_health, filter);

  if (view.total_findings == 0) {
    item.status = CompletenessStatus::Present;
    item.detail = "0 broken links across " + std::to_string(files_set.size()) +
                  (files_set.size() == 1 ? " doc" : " docs");
  } else {
    item.status = CompletenessStatus::Missing;
    item.detail = std::to_string(view.total_findings) +
                  (view.total_findings == 1 ? " broken link in " : " broken links in ") +
                  std::to_string(view.file_groups.size()) +
                  (view.file_groups.size() == 1 ? " doc" : " docs");
    if (!view.file_groups.empty() && !view.file_groups[0].findings.empty()) {
      const auto& first = view.file_groups[0].findings[0];
      attach_file(item, first.source, {}, first.line);
    }
  }
  return item;
}

inline bool is_undecided_conf(std::string_view conf) {
  const std::string c = to_lower(conf);
  return c.empty() || c == "inferred" || c == "open" || c == "unknown";
}

}  // namespace detail_atlas_completeness_model

}  // namespace rp::dashboard::atlas_shell
