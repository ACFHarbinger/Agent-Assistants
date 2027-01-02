#include "atlas_model.hpp"

#include "atlas_model_detail.hpp"

#include <algorithm>
#include <array>

namespace rp::dashboard::atlas {

namespace {

PlacementConfidence merge_placement_confidence(PlacementConfidence a, PlacementConfidence b) {
  if (a == PlacementConfidence::Open || b == PlacementConfidence::Open) {
    return PlacementConfidence::Open;
  }
  if (a == PlacementConfidence::Inferred || b == PlacementConfidence::Inferred) {
    return PlacementConfidence::Inferred;
  }
  return PlacementConfidence::Overseer;
}

CoordConfidence merge_coord_confidence(CoordConfidence a, CoordConfidence b) {
  if (a == CoordConfidence::Unknown || b == CoordConfidence::Unknown) {
    return CoordConfidence::Unknown;
  }
  if (a == CoordConfidence::Drafted || b == CoordConfidence::Drafted) {
    return CoordConfidence::Drafted;
  }
  return CoordConfidence::OverseerReviewed;
}

bool is_causeway_pin(std::string_view id) {
  return id == "iron_conservatory" || id == "quicksilver_gallery" || id == "annex";
}

}  // namespace

// ---------------------------------------------------------------------------
// 5. Zoom-band filtering, clustering, pip-aware priority AABB label declutter
// ---------------------------------------------------------------------------

bool zoom_band_visible(ZoomBand band, double zoom) {
  switch (band) {
    case ZoomBand::World: return true;
    case ZoomBand::Regional: return zoom >= 1.5;
    case ZoomBand::Local: return zoom >= 2.5;
  }
  return true;
}

std::vector<LaidOutItem> layout_pins(const std::vector<MapPin>& pins,
                                     const MapView& view,
                                     double viewport_w, double viewport_h,
                                     int plate_w, int plate_h,
                                     const LayoutOptions& opts) {
  struct ProjectedPin {
    const MapPin* pin = nullptr;
    double u = 0.0;
    double v = 0.0;
    double sx = 0.0;
    double sy = 0.0;
    bool dimmed = false;
    bool causeway = false;
  };

  const std::string query_lower = to_lower_ascii(opts.search_query);
  const bool has_highlight_set = !opts.highlighted_pin_ids.empty();

  std::vector<ProjectedPin> active;
  active.reserve(pins.size());
  for (const auto& p : pins) {
    if (!zoom_band_visible(p.zoom_band, view.zoom)) continue;
    if (opts.undecided_only && !p.is_undecided()) continue;

    double u = p.u;
    double v = p.v;
    if (auto it = opts.uv_overrides.find(p.id); it != opts.uv_overrides.end()) {
      u = it->second.x;
      v = it->second.y;
    }
    const Point2D sc = uv_to_screen(view, u, v, plate_w, plate_h);

    bool dimmed = false;
    if (!query_lower.empty() && !p.matches_query(query_lower)) dimmed = true;
    if (has_highlight_set && opts.highlighted_pin_ids.count(p.id) == 0) dimmed = true;

    active.push_back(ProjectedPin{&p, u, v, sc.x, sc.y, dimmed, is_causeway_pin(p.id)});
  }

  // Deterministic single-linkage clustering in screen space.
  const std::size_t n = active.size();
  std::vector<std::size_t> parent(n);
  for (std::size_t i = 0; i < n; ++i) parent[i] = i;

  auto find_root = [&](std::size_t x) {
    while (parent[x] != x) {
      parent[x] = parent[parent[x]];
      x = parent[x];
    }
    return x;
  };
  auto unite = [&](std::size_t a, std::size_t b) {
    a = find_root(a);
    b = find_root(b);
    if (a != b) parent[std::max(a, b)] = std::min(a, b);
  };

  if (opts.enable_clustering && opts.cluster_radius_px > 0.0) {
    const double r2 = opts.cluster_radius_px * opts.cluster_radius_px;
    for (std::size_t i = 0; i < n; ++i) {
      for (std::size_t j = i + 1; j < n; ++j) {
        // Keep the Causeway badge distinct when compact views bring Sanctum within range.
        if (active[i].causeway != active[j].causeway) continue;
        const double dx = active[i].sx - active[j].sx;
        const double dy = active[i].sy - active[j].sy;
        if (dx * dx + dy * dy <= r2) {
          unite(i, j);
        }
      }
    }
  }

  std::map<std::size_t, std::vector<std::size_t>> groups;
  for (std::size_t i = 0; i < n; ++i) {
    groups[find_root(i)].push_back(i);
  }

  const int max_pips = opts.show_pin_portraits ? max_pin_portrait_pips(view.zoom) : 0;
  const double single_r = opts.show_pin_medallions ? pin_medallion_radius(view.zoom)
                                                   : opts.marker_radius_px;

  std::vector<LaidOutItem> items;
  items.reserve(groups.size());

  for (auto& [root_idx, members] : groups) {
    (void)root_idx;
    std::sort(members.begin(), members.end(), [&](std::size_t a, std::size_t b) {
      if (active[a].pin->priority != active[b].pin->priority) {
        return active[a].pin->priority > active[b].pin->priority;
      }
      return active[a].pin->id < active[b].pin->id;
    });

    LaidOutItem item;
    if (members.size() == 1) {
      const ProjectedPin& pp = active[members[0]];
      item.id = pp.pin->id;
      item.is_cluster = false;
      item.member_ids = {pp.pin->id};
      item.label = pp.pin->title;
      item.u = pp.u;
      item.v = pp.v;
      item.sx = pp.sx;
      item.sy = pp.sy;
      item.marker_rect = Rect2D{pp.sx - single_r, pp.sy - single_r, 2.0 * single_r, 2.0 * single_r};
      item.dimmed = pp.dimmed;
      item.selected = (!opts.selected_pin_id.empty() && opts.selected_pin_id == pp.pin->id);
      item.hovered = (!opts.hovered_item_id.empty() && opts.hovered_item_id == pp.pin->id);
      item.placement_confidence = pp.pin->placement_confidence;
      item.coord_confidence = pp.pin->coord_confidence;
      item.has_untyped_link = pp.pin->has_untyped_character_link();
      item.priority = pp.pin->priority;

      if (max_pips > 0 && !pp.pin->characters.empty()) {
        std::set<std::string> seen_chars;
        std::vector<std::string> unique_chars;
        for (const auto& ch : pp.pin->characters) {
          const std::string cid = to_lower_ascii(ch.id);
          if (!cid.empty() && seen_chars.insert(cid).second) {
            unique_chars.push_back(cid);
          }
        }
        const int take = std::min(max_pips, static_cast<int>(unique_chars.size()));
        for (int k = 0; k < take; ++k) {
          item.pip_character_ids.push_back(unique_chars[static_cast<std::size_t>(k)]);
        }
        item.pip_overflow_count = std::max(0, static_cast<int>(unique_chars.size()) - take);

        // Bottom-right shoulder footprint for avatar pips (diameter 18 px, step 12 px).
        const double pip_d = 18.0;
        const double pip_step = 12.0;
        const int slots = take + (item.pip_overflow_count > 0 ? 1 : 0);
        const double start_x = pp.sx + single_r * 0.45;
        const double start_y = pp.sy + single_r * 0.35;
        const double foot_w = pip_d + static_cast<double>(std::max(0, slots - 1)) * pip_step;
        item.pip_footprint_rect = Rect2D{start_x, start_y, foot_w, pip_d};
      }
    } else {
      item.is_cluster = true;
      double sum_u = 0.0, sum_v = 0.0, sum_sx = 0.0, sum_sy = 0.0;
      bool all_dimmed = true;
      bool any_selected = false;
      bool any_untyped = false;
      PlacementConfidence pc = PlacementConfidence::Overseer;
      CoordConfidence cc = CoordConfidence::OverseerReviewed;
      int max_prio = -1000000;

      for (std::size_t idx : members) {
        const ProjectedPin& pp = active[idx];
        item.member_ids.push_back(pp.pin->id);
        sum_u += pp.u;
        sum_v += pp.v;
        sum_sx += pp.sx;
        sum_sy += pp.sy;
        all_dimmed = all_dimmed && pp.dimmed;
        if (!opts.selected_pin_id.empty() && opts.selected_pin_id == pp.pin->id) {
          any_selected = true;
        }
        if (pp.pin->has_untyped_character_link()) any_untyped = true;
        pc = merge_placement_confidence(pc, pp.pin->placement_confidence);
        cc = merge_coord_confidence(cc, pp.pin->coord_confidence);
        max_prio = std::max(max_prio, pp.pin->priority);
      }

      const double count = static_cast<double>(members.size());
      item.u = sum_u / count;
      item.v = sum_v / count;
      item.sx = sum_sx / count;
      item.sy = sum_sy / count;
      const double r = opts.cluster_radius_badge_px;
      item.marker_rect = Rect2D{item.sx - r, item.sy - r, 2.0 * r, 2.0 * r};
      item.dimmed = all_dimmed;
      item.placement_confidence = pc;
      item.coord_confidence = cc;
      item.has_untyped_link = any_untyped;
      item.priority = max_prio + 5;

      if (active[members.front()].causeway) {
        item.id = "causeway_island";
        item.label = "Causeway Island (" + std::to_string(members.size()) + ")";
      } else {
        item.id = "cluster:" + item.member_ids.front();
        item.label = active[members.front()].pin->title + " (+" +
                     std::to_string(members.size() - 1) + ")";
      }
      item.selected = any_selected || (!opts.selected_pin_id.empty() &&
                                       opts.selected_pin_id == item.id);
      item.hovered = (!opts.hovered_item_id.empty() && opts.hovered_item_id == item.id);
    }
    items.push_back(std::move(item));
  }

  // Sort for priority-ordered label placement (selected/hovered first, then priority desc).
  std::sort(items.begin(), items.end(), [](const LaidOutItem& a, const LaidOutItem& b) {
    if (a.selected != b.selected) return a.selected > b.selected;
    if (a.hovered != b.hovered) return a.hovered > b.hovered;
    if (a.dimmed != b.dimmed) return a.dimmed < b.dimmed;
    if (a.priority != b.priority) return a.priority > b.priority;
    return a.id < b.id;
  });

  // Precompute each item's full occupied marker+pip footprint so no label ever collides
  // with a pin medallion OR its bottom-right character avatar pips!
  std::vector<Rect2D> item_footprints;
  item_footprints.reserve(items.size());
  for (const auto& it : items) {
    Rect2D fp = it.marker_rect.expanded(3.0);
    if (!it.pip_footprint_rect.empty()) {
      fp = fp.united(it.pip_footprint_rect.expanded(2.0));
    }
    item_footprints.push_back(fp);
  }

  std::vector<Rect2D> placed_labels;
  placed_labels.reserve(items.size());

  const Rect2D viewport_rect{4.0, 4.0, std::max(0.0, viewport_w - 8.0),
                             std::max(0.0, viewport_h - 8.0)};

  for (std::size_t i = 0; i < items.size(); ++i) {
    auto& it = items[i];
    const std::size_t prefix_chars =
        (!it.is_cluster && it.placement_confidence != PlacementConfidence::Overseer) ? 2 : 0;
    const double lw = std::max(
        52.0,
        static_cast<double>(it.label.size() + prefix_chars) * opts.label_char_width_px +
            opts.label_pad_x_px);
    const double lh = opts.label_height_px;
    const double r = it.marker_rect.w * 0.5;
    const double off = r + 7.0;
    const double right_off =
        it.pip_footprint_rect.empty() ? off : std::max(off, it.pip_footprint_rect.right() - it.sx + 6.0);
    const double bottom_off =
        it.pip_footprint_rect.empty() ? off : std::max(off, it.pip_footprint_rect.bottom() - it.sy + 5.0);

    // 8 anchor candidates around the marker (clear of bottom-right avatar pip shoulder):
    // Top, Right, Left, Bottom, Top-Right, Top-Left, Bottom-Left, Bottom-Right.
    const std::array<Rect2D, 8> candidates = {{
        Rect2D{it.sx - lw * 0.5, it.sy - off - lh, lw, lh},               // Top
        Rect2D{it.sx + right_off, it.sy - lh * 0.5, lw, lh},              // Right
        Rect2D{it.sx - off - lw, it.sy - lh * 0.5, lw, lh},               // Left
        Rect2D{it.sx - lw * 0.5, it.sy + bottom_off, lw, lh},             // Bottom
        Rect2D{it.sx + off * 0.7, it.sy - off - lh * 0.85, lw, lh},       // Top-Right
        Rect2D{it.sx - off * 0.7 - lw, it.sy - off - lh * 0.85, lw, lh},  // Top-Left
        Rect2D{it.sx - off * 0.7 - lw, it.sy + bottom_off * 0.85, lw, lh},// Bottom-Left
        Rect2D{it.sx + right_off * 0.8, it.sy + bottom_off * 0.85, lw, lh}, // Bottom-Right
    }};

    for (const Rect2D& cand : candidates) {
      if (opts.keep_labels_in_viewport && !viewport_rect.empty()) {
        if (cand.left() < viewport_rect.left() || cand.right() > viewport_rect.right() ||
            cand.top() < viewport_rect.top() || cand.bottom() > viewport_rect.bottom()) {
          continue;
        }
      }
      const Rect2D padded = cand.expanded(opts.label_gap_px * 0.5);
      bool collides = false;
      for (const Rect2D& prev : placed_labels) {
        if (padded.intersects(prev.expanded(opts.label_gap_px * 0.5))) {
          collides = true;
          break;
        }
      }
      if (collides) continue;
      for (std::size_t j = 0; j < items.size(); ++j) {
        if (cand.intersects(item_footprints[j])) {
          collides = true;
          break;
        }
      }
      if (!collides) {
        it.label_rect = cand;
        it.label_visible = true;
        placed_labels.push_back(cand);
        break;
      }
    }
  }

  // Reverse paint order so highest-priority / selected items paint on top (last in vector).
  std::reverse(items.begin(), items.end());
  return items;
}

std::optional<std::size_t> hit_test_layout(const std::vector<LaidOutItem>& items,
                                           double sx, double sy,
                                           double extra_hit_pad_px) {
  // Check markers & avatar pip shoulders first in reverse paint order (topmost wins).
  for (std::size_t k = items.size(); k > 0; --k) {
    const std::size_t idx = k - 1;
    if (items[idx].marker_rect.expanded(extra_hit_pad_px).contains(sx, sy)) {
      return idx;
    }
    if (!items[idx].pip_footprint_rect.empty() &&
        items[idx].pip_footprint_rect.expanded(2.0).contains(sx, sy)) {
      return idx;
    }
  }
  // Then check visible label pills in reverse paint order.
  for (std::size_t k = items.size(); k > 0; --k) {
    const std::size_t idx = k - 1;
    if (items[idx].label_visible && items[idx].label_rect.expanded(2.0).contains(sx, sy)) {
      return idx;
    }
  }
  return std::nullopt;
}

}  // namespace rp::dashboard::atlas
