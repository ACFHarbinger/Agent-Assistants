#include "screens/atlas/shell/atlas_completeness_model_detail.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_completeness_model;

const CompletenessItem* EntityCompleteness::find_item(CompletenessItemId item_id) const {
  for (const auto& item : items) {
    if (item.id == item_id) return &item;
  }
  return nullptr;
}

EntityCompleteness evaluate_character_completeness(const AtlasIndex& idx,
                                                   const AtlasCharacter& ch,
                                                   const CompletenessFeeds& feeds) {
  EntityCompleteness out;
  out.kind = CompletenessEntityKind::Character;
  out.id = ch.id;
  out.display_name = ch.name.empty() ? ch.id : ch.name;
  out.subtitle = ch.kind.empty() ? "character" : ch.kind;

  // 1. Portrait & tier.
  {
    CompletenessItem item;
    item.id = CompletenessItemId::Portrait;
    item.label = "Portrait & tier";
    if (ch.portrait.available && !ch.portrait.tier.empty()) {
      item.status = CompletenessStatus::Present;
      item.detail = ch.portrait.tier;
      if (!ch.portrait.path.empty()) {
        item.detail += " · " + concordance_file_basename(ch.portrait.path);
      }
      attach_source(item, ch.portrait.source);
    } else if (ch.portrait.available) {
      item.status = CompletenessStatus::Missing;
      item.detail = "Portrait mapped, tier unknown (?)";
      attach_source(item, ch.portrait.source);
    } else {
      item.status = CompletenessStatus::Missing;
      item.detail = "No portrait mapped";
      if (!ch.brief.file.empty()) {
        attach_source(item, ch.brief);
      } else if (!ch.lore.file.empty()) {
        attach_source(item, ch.lore);
      }
    }
    out.items.push_back(std::move(item));
  }

  // 2. Brief.
  {
    CompletenessItem item;
    item.id = CompletenessItemId::Brief;
    item.label = "Brief";
    if (!ch.brief.file.empty()) {
      item.status = CompletenessStatus::Present;
      item.detail = short_source_cite(ch.brief);
      attach_source(item, ch.brief);
    } else {
      item.status = CompletenessStatus::Missing;
      item.detail = "No character brief";
      if (!ch.lore.file.empty()) {
        attach_source(item, ch.lore);
      } else if (!ch.squad_source.file.empty()) {
        attach_source(item, ch.squad_source);
      }
    }
    out.items.push_back(std::move(item));
  }

  // 3. Bible section.
  {
    CompletenessItem item;
    item.id = CompletenessItemId::BibleSection;
    item.label = "Bible section";
    if (!ch.lore.file.empty()) {
      item.status = CompletenessStatus::Present;
      item.detail = short_source_cite(ch.lore);
      attach_source(item, ch.lore);
    } else {
      item.status = CompletenessStatus::Missing;
      item.detail = ch.squad_source.file.empty() ? "No lore bible section"
                                                 : "No lore bible section (squad roster only)";
      if (!ch.squad_source.file.empty()) {
        attach_source(item, ch.squad_source);
      } else if (!ch.brief.file.empty()) {
        attach_source(item, ch.brief);
      }
    }
    out.items.push_back(std::move(item));
  }

  // 4. §7 edges.
  out.items.push_back(eval_section7_edges(idx, ch.id, true));

  // 5. Home pin.
  {
    CompletenessItem item;
    item.id = CompletenessItemId::HomePin;
    item.label = "Home pin";
    const AtlasRegion* primary_region = nullptr;
    std::string role;
    SourceRef link_source;
    if (!ch.links.empty()) {
      primary_region = find_region(idx, ch.links[0].region_id);
      role = ch.links[0].role;
      link_source = ch.links[0].source;
      for (const auto& lk : ch.links) {
        if (to_lower(lk.role) == "origin") {
          primary_region = find_region(idx, lk.region_id);
          role = lk.role;
          link_source = lk.source;
          break;
        }
      }
    }
    if (!primary_region) {
      for (const auto& r : idx.regions) {
        for (const auto& rc : r.characters) {
          if (rc.character_id == ch.id) {
            primary_region = &r;
            role = rc.role;
            link_source = rc.source;
            break;
          }
        }
        if (primary_region) break;
      }
    }
    if (primary_region) {
      item.status = CompletenessStatus::Present;
      item.detail = primary_region->title + " (" + display_role(role) + ")";
      if (is_text_openable_path(link_source.file)) {
        attach_source(item, link_source);
      } else {
        attach_file(item, kWorldMapFile);
      }
    } else {
      item.status = CompletenessStatus::Missing;
      item.detail = "No home pin on world map";
      attach_file(item, kWorldMapFile);
    }
    out.items.push_back(std::move(item));
  }

  // 6. Open questions (#302).
  out.items.push_back(eval_open_questions(feeds, ch.id, out.display_name, "character"));

  // 7. Doc mentions (#301).
  out.items.push_back(eval_doc_mentions(feeds, ch.id, "character"));

  // 8. Broken doc links (#307).
  std::vector<std::string> extra_docs;
  if (!ch.brief.file.empty()) extra_docs.push_back(ch.brief.file);
  if (!ch.lore.file.empty()) extra_docs.push_back(ch.lore.file);
  if (!ch.squad_source.file.empty()) extra_docs.push_back(ch.squad_source.file);
  out.items.push_back(eval_broken_doc_links(feeds, ch.id, "character", extra_docs));

  finalize_counts(out);
  return out;
}

EntityCompleteness evaluate_region_completeness(const AtlasIndex& idx, const AtlasRegion& r,
                                                const CompletenessFeeds& feeds) {
  EntityCompleteness out;
  out.kind = CompletenessEntityKind::Region;
  out.id = r.id;
  out.display_name = r.title.empty() ? r.id : r.title;
  out.subtitle = "region";

  // 1-2. Portrait & Brief: not applicable to regions.
  out.items.push_back({CompletenessItemId::Portrait, "Portrait & tier",
                       CompletenessStatus::NotApplicable, "Not applicable to regions", {}, {}, 0});
  out.items.push_back({CompletenessItemId::Brief, "Brief", CompletenessStatus::NotApplicable,
                       "Not applicable to regions", {}, {}, 0});

  // 3. Bible / canon source.
  {
    CompletenessItem item;
    item.id = CompletenessItemId::BibleSection;
    item.label = "Bible section";
    const bool decided_place = !is_undecided_conf(r.placement_confidence);
    if (!r.source.empty() && decided_place) {
      item.status = CompletenessStatus::Present;
      item.detail = short_source_cite(r.source);
      if (is_text_openable_path(r.source.file)) {
        attach_source(item, r.source);
      } else {
        attach_file(item, kWorldMapFile);
      }
    } else {
      item.status = CompletenessStatus::Missing;
      item.detail = "Placement " + display_confidence(r.placement_confidence) +
                    " — unconfirmed source";
      attach_file(item, kWorldMapFile);
    }
    out.items.push_back(std::move(item));
  }

  // 4. §7 edges.
  out.items.push_back(eval_section7_edges(idx, r.id, true));

  // 5. Home pin / coordinates.
  {
    CompletenessItem item;
    item.id = CompletenessItemId::HomePin;
    item.label = "Home pin";
    const bool coord_reviewed = to_lower(r.coord_confidence) == "overseer_reviewed";
    const bool place_decided = !is_undecided_conf(r.placement_confidence);
    if (r.has_uv && place_decided && coord_reviewed) {
      item.status = CompletenessStatus::Present;
      item.detail = "Placed (" + display_confidence(r.placement_confidence) + " / " +
                    display_coord_confidence(r.coord_confidence) + ")";
    } else {
      item.status = CompletenessStatus::Missing;
      if (!r.has_uv) {
        item.detail = "Missing map coordinates";
      } else if (!place_decided) {
        item.detail = "Placement " + display_confidence(r.placement_confidence) + " · spot " +
                      display_coord_confidence(r.coord_confidence);
      } else {
        item.detail = "Coordinates " + display_coord_confidence(r.coord_confidence) +
                      " (not overseer-reviewed)";
      }
    }
    attach_file(item, kWorldMapFile);
    out.items.push_back(std::move(item));
  }

  // 6-8. Open questions, doc mentions, broken doc links.
  out.items.push_back(eval_open_questions(feeds, r.id, out.display_name, "region"));
  out.items.push_back(eval_doc_mentions(feeds, r.id, "region"));
  std::vector<std::string> extra_docs;
  if (!r.source.file.empty()) extra_docs.push_back(r.source.file);
  out.items.push_back(eval_broken_doc_links(feeds, r.id, "region", extra_docs));

  finalize_counts(out);
  return out;
}

EntityCompleteness evaluate_faction_completeness(const AtlasIndex& idx, const AtlasFaction& fac,
                                                 const CompletenessFeeds& feeds) {
  EntityCompleteness out;
  out.kind = CompletenessEntityKind::Faction;
  out.id = fac.id;
  out.display_name = fac.name.empty() ? fac.id : fac.name;
  out.subtitle = "faction";

  out.items.push_back({CompletenessItemId::Portrait, "Portrait & tier",
                       CompletenessStatus::NotApplicable, "Not applicable to factions", {}, {}, 0});
  out.items.push_back({CompletenessItemId::Brief, "Brief", CompletenessStatus::NotApplicable,
                       "Not applicable to factions", {}, {}, 0});

  // 3. Bible section.
  {
    CompletenessItem item;
    item.id = CompletenessItemId::BibleSection;
    item.label = "Bible section";
    if (!fac.source.file.empty()) {
      item.status = CompletenessStatus::Present;
      item.detail = short_source_cite(fac.source);
      attach_source(item, fac.source);
    } else {
      item.status = CompletenessStatus::Missing;
      item.detail = "No lore bible section";
    }
    out.items.push_back(std::move(item));
  }

  // 4. §7 edges.
  out.items.push_back(eval_section7_edges(idx, fac.id, true));

  // 5. Home pin (via pinned members or matching region).
  {
    CompletenessItem item;
    item.id = CompletenessItemId::HomePin;
    item.label = "Home pin";
    const AtlasRegion* linked = nullptr;
    for (const auto& mid : fac.members) {
      if (const AtlasCharacter* ch = find_character(idx, mid)) {
        if (!ch->links.empty()) {
          linked = find_region(idx, ch->links[0].region_id);
          if (linked) break;
        }
      }
    }
    if (linked) {
      item.status = CompletenessStatus::Present;
      item.detail = linked->title + " (via member)";
    } else {
      item.status = CompletenessStatus::Missing;
      item.detail = "No pinned home region";
    }
    attach_file(item, kWorldMapFile);
    out.items.push_back(std::move(item));
  }

  // 6-8. Open questions, doc mentions, broken doc links.
  out.items.push_back(eval_open_questions(feeds, fac.id, out.display_name, "faction"));
  out.items.push_back(eval_doc_mentions(feeds, fac.id, "faction"));
  std::vector<std::string> extra_docs;
  if (!fac.source.file.empty()) extra_docs.push_back(fac.source.file);
  out.items.push_back(eval_broken_doc_links(feeds, fac.id, "faction", extra_docs));

  finalize_counts(out);
  return out;
}

}  // namespace rp::dashboard::atlas_shell
