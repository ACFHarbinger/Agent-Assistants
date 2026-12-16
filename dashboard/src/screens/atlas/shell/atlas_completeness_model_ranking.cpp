#include "screens/atlas/shell/atlas_completeness_model_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_completeness_model;

EntityCompleteness evaluate_building_completeness(const AtlasIndex& idx,
                                                  const AtlasRegion& parent_region,
                                                  const AtlasBuilding& b,
                                                  const CompletenessFeeds& feeds) {
  EntityCompleteness out;
  out.kind = CompletenessEntityKind::Building;
  out.id = b.id;
  out.parent_region_id = parent_region.id;
  out.display_name = b.title.empty() ? b.id : b.title;
  out.subtitle = "building · " + (parent_region.title.empty() ? parent_region.id : parent_region.title);

  out.items.push_back({CompletenessItemId::Portrait, "Portrait & tier",
                       CompletenessStatus::NotApplicable, "Not applicable to buildings", {}, {},
                       0});
  out.items.push_back({CompletenessItemId::Brief, "Brief", CompletenessStatus::NotApplicable,
                       "Not applicable to buildings", {}, {}, 0});

  // 3. Bible / brief source.
  {
    CompletenessItem item;
    item.id = CompletenessItemId::BibleSection;
    item.label = "Bible section";
    const bool decided_place = !is_undecided_conf(b.placement_confidence);
    if (!b.source.empty() && decided_place) {
      item.status = CompletenessStatus::Present;
      item.detail = short_source_cite(b.source);
      if (is_text_openable_path(b.source.file)) {
        attach_source(item, b.source);
      } else {
        attach_file(item, kWorldMapFile);
      }
    } else {
      item.status = CompletenessStatus::Missing;
      item.detail = "Placement " + display_confidence(b.placement_confidence) +
                    " — unconfirmed source";
      attach_file(item, kWorldMapFile);
    }
    out.items.push_back(std::move(item));
  }

  // 4. §7 edges (buildings are not §7 graph nodes).
  out.items.push_back(eval_section7_edges(idx, b.id, false));

  // 5. Home pin / building coordinates + kind.
  {
    CompletenessItem item;
    item.id = CompletenessItemId::HomePin;
    item.label = "Home pin";
    const bool coord_reviewed = to_lower(b.coord_confidence) == "overseer_reviewed";
    const bool place_decided = !is_undecided_conf(b.placement_confidence);
    if (b.has_uv && !b.kind.empty() && place_decided && coord_reviewed) {
      item.status = CompletenessStatus::Present;
      item.detail = parent_region.title + " (" + b.kind + ", overseer-reviewed)";
    } else {
      item.status = CompletenessStatus::Missing;
      if (!b.has_uv) {
        item.detail = "Missing building map coordinates";
      } else if (b.kind.empty()) {
        item.detail = "Building kind unknown (?)";
      } else if (!place_decided) {
        item.detail = "Placement " + display_confidence(b.placement_confidence) + " · spot " +
                      display_coord_confidence(b.coord_confidence);
      } else {
        item.detail = "Coordinates " + display_coord_confidence(b.coord_confidence) +
                      " (not overseer-reviewed)";
      }
    }
    attach_file(item, kWorldMapFile);
    out.items.push_back(std::move(item));
  }

  // 6-8. Open questions, doc mentions, broken doc links.
  out.items.push_back(eval_open_questions(feeds, b.id, out.display_name, "building"));
  out.items.push_back(eval_doc_mentions(feeds, b.id, "building"));
  std::vector<std::string> extra_docs;
  if (!b.source.file.empty()) extra_docs.push_back(b.source.file);
  out.items.push_back(eval_broken_doc_links(feeds, b.id, "building", extra_docs));

  finalize_counts(out);
  return out;
}

EntityCompleteness evaluate_entity_completeness(const AtlasIndex& idx,
                                                CompletenessEntityKind kind,
                                                std::string_view entity_id,
                                                std::string_view parent_region_id,
                                                const CompletenessFeeds& feeds) {
  switch (kind) {
    case CompletenessEntityKind::Character:
      if (const AtlasCharacter* ch = find_character(idx, entity_id)) {
        return evaluate_character_completeness(idx, *ch, feeds);
      }
      break;
    case CompletenessEntityKind::Region:
      if (const AtlasRegion* r = find_region(idx, entity_id)) {
        return evaluate_region_completeness(idx, *r, feeds);
      }
      break;
    case CompletenessEntityKind::Faction:
      if (const AtlasFaction* f = find_faction(idx, entity_id)) {
        return evaluate_faction_completeness(idx, *f, feeds);
      }
      break;
    case CompletenessEntityKind::Building: {
      const FoundBuilding fb = find_building(idx, entity_id, parent_region_id);
      if (fb.region && fb.building) {
        return evaluate_building_completeness(idx, *fb.region, *fb.building, feeds);
      }
      break;
    }
  }
  EntityCompleteness empty;
  empty.kind = kind;
  empty.id = std::string(entity_id);
  empty.display_name = std::string(entity_id);
  return empty;
}

std::vector<EntityCompleteness> build_completeness_ranking(const AtlasIndex& idx,
                                                           const CompletenessFeeds& feeds,
                                                           bool only_with_missing) {
  std::vector<EntityCompleteness> out;
  out.reserve(idx.characters.size() + idx.regions.size() + idx.factions.size() + 16);

  auto push_if = [&](EntityCompleteness c) {
    if (!only_with_missing || c.missing_count > 0) {
      out.push_back(std::move(c));
    }
  };

  for (const auto& ch : idx.characters) {
    push_if(evaluate_character_completeness(idx, ch, feeds));
  }
  for (const auto& r : idx.regions) {
    push_if(evaluate_region_completeness(idx, r, feeds));
    for (const auto& b : r.buildings) {
      push_if(evaluate_building_completeness(idx, r, b, feeds));
    }
  }
  for (const auto& f : idx.factions) {
    push_if(evaluate_faction_completeness(idx, f, feeds));
  }

  std::sort(out.begin(), out.end(),
            [](const EntityCompleteness& a, const EntityCompleteness& b) {
              if (a.missing_count != b.missing_count) return a.missing_count > b.missing_count;
              // Tie-break: lower completion ratio first (e.g. 2/5 before 4/8).
              const int a_lhs = a.present_count * std::max(1, b.applicable_count);
              const int b_lhs = b.present_count * std::max(1, a.applicable_count);
              if (a_lhs != b_lhs) return a_lhs < b_lhs;
              const std::string an = to_lower(a.display_name);
              const std::string bn = to_lower(b.display_name);
              if (an != bn) return an < bn;
              return a.id < b.id;
            });
  return out;
}

std::string format_completeness_header(const EntityCompleteness& c) {
  if (c.applicable_count == 0) return "What's missing";
  if (c.missing_count == 0 && c.pending_count == 0) {
    return "What's missing — " + std::to_string(c.present_count) + "/" +
           std::to_string(c.applicable_count) + " complete ✓";
  }
  std::string out = "What's missing — " + std::to_string(c.present_count) + "/" +
                    std::to_string(c.applicable_count) + " · " +
                    std::to_string(c.missing_count) + " missing";
  if (c.pending_count > 0) {
    out += " (" + std::to_string(c.pending_count) + " loading)";
  }
  return out;
}

std::string format_ranking_row_text(const EntityCompleteness& c) {
  std::string out = c.display_name + " (" + c.subtitle + ") — " +
                    std::to_string(c.missing_count) + " missing";
  if (!c.missing_labels.empty()) {
    out += ": ";
    for (size_t i = 0; i < c.missing_labels.size(); ++i) {
      if (i > 0) out += ", ";
      out += c.missing_labels[i];
    }
  }
  return out;
}

}  // namespace rp::dashboard::atlas_shell
