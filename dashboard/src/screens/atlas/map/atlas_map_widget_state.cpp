#include "atlas_map_widget.hpp"

#include "atlas_map_widget_detail.hpp"

#include <QCheckBox>
#include <QFrame>
#include <QLabel>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas {

void AtlasMapWidget::set_selected_pin(const QString& pin_id) {
  const std::string next = pin_id.toStdString();
  if (!next.empty()) nudge_focus_building_ = false;
  // A direct pin selection ends character focus, even on the same region.
  if (layout_opts_.selected_pin_id == next && layout_opts_.highlighted_pin_ids.empty()) return;
  layout_opts_.highlighted_pin_ids.clear();
  layout_opts_.selected_pin_id = next;
  sync_selection_pulse_timer();
  rebuild_layout();
  update();
}

void AtlasMapWidget::set_hovered_pin(const QString& pin_id) {
  set_hovered_item(pin_id.toStdString());
}

void AtlasMapWidget::set_undecided_only(bool enabled) {
  if (layout_opts_.undecided_only == enabled) return;
  layout_opts_.undecided_only = enabled;
  rebuild_layout();
  update();
}

void AtlasMapWidget::set_search_query(const QString& query) {
  const std::string next = query.trimmed().toStdString();
  if (layout_opts_.search_query == next) return;
  layout_opts_.search_query = next;
  rebuild_layout();
  update();
}

void AtlasMapWidget::set_highlighted_pins(const QSet<QString>& pin_ids) {
  layout_opts_.highlighted_pin_ids.clear();
  for (const QString& id : pin_ids) {
    layout_opts_.highlighted_pin_ids.insert(id.toStdString());
  }
  rebuild_layout();
  update();
}

void AtlasMapWidget::set_clustering_enabled(bool enabled) {
  if (layout_opts_.enable_clustering == enabled) return;
  layout_opts_.enable_clustering = enabled;
  rebuild_layout(/*trigger_cluster_anim=*/true);
  update();
}

void AtlasMapWidget::set_show_hud(bool visible) {
  show_hud_ = visible;
  if (hud_bar_) hud_bar_->setVisible(visible);
  if (!visible && layers_popover_) {
    layers_popover_->setVisible(false);
    if (layers_btn_) layers_btn_->setChecked(false);
  }
  update();
}

void AtlasMapWidget::set_safe_share(bool enabled) {
  if (safe_share_ == enabled) return;
  safe_share_ = enabled;
  portrait_generation_.fetch_add(1);
  portrait_in_flight_.clear();
  update();
}

void AtlasMapWidget::set_animations_enabled(bool enabled) {
  if (animations_enabled_ == enabled) return;
  animations_enabled_ = enabled;
  if (!enabled) {
    finish_animations_now();
  }
  sync_selection_pulse_timer();
  update();
}

void AtlasMapWidget::set_region_art_enabled(bool enabled) {
  if (region_art_enabled_ == enabled) return;
  region_art_enabled_ = enabled;
  if (region_art_chk_ && region_art_chk_->isChecked() != enabled) {
    region_art_chk_->blockSignals(true);
    region_art_chk_->setChecked(enabled);
    region_art_chk_->blockSignals(false);
  }
  emit region_art_toggled(enabled);
  update();
}

void AtlasMapWidget::set_region_art_opacity(double opacity) {
  const double clamped = std::clamp(opacity, 0.0, 1.0);
  if (std::fabs(region_art_opacity_ - clamped) < 1e-4) return;
  region_art_opacity_ = clamped;
  const int pct = static_cast<int>(std::llround(clamped * 100.0));
  if (region_opacity_slider_ && region_opacity_slider_->value() != pct) {
    region_opacity_slider_->blockSignals(true);
    region_opacity_slider_->setValue(pct);
    region_opacity_slider_->blockSignals(false);
  }
  if (region_opacity_label_) {
    region_opacity_label_->setText(QString("%1%").arg(pct));
  }
  update();
}

void AtlasMapWidget::set_pin_portraits_enabled(bool enabled) {
  if (layout_opts_.show_pin_portraits == enabled) return;
  layout_opts_.show_pin_portraits = enabled;
  if (pin_portraits_chk_ && pin_portraits_chk_->isChecked() != enabled) {
    pin_portraits_chk_->blockSignals(true);
    pin_portraits_chk_->setChecked(enabled);
    pin_portraits_chk_->blockSignals(false);
  }
  rebuild_layout();
  emit pin_portraits_toggled(enabled);
  update();
}

void AtlasMapWidget::set_pin_medallions_enabled(bool enabled) {
  if (layout_opts_.show_pin_medallions == enabled) return;
  layout_opts_.show_pin_medallions = enabled;
  rebuild_layout();
  update();
}

void AtlasMapWidget::set_changed_since_enabled(bool enabled) {
  if (changed_since_enabled_ == enabled) return;
  changed_since_enabled_ = enabled;
  if (changed_since_chk_ && changed_since_chk_->isChecked() != enabled) {
    changed_since_chk_->blockSignals(true);
    changed_since_chk_->setChecked(enabled);
    changed_since_chk_->blockSignals(false);
  }
  update_changed_since_checkbox_label();
  sync_selection_pulse_timer();
  emit changed_since_toggled(enabled);
  update();
}

void AtlasMapWidget::set_change_highlights(MapChangeHighlights highlights) {
  change_highlights_ = std::move(highlights);
  update_changed_since_checkbox_label();
  sync_selection_pulse_timer();
  update();
}

QString AtlasMapWidget::changed_since_layers_label() const {
  return changed_since_chk_ ? changed_since_chk_->text()
                            : QString::fromStdString(format_change_layers_label(change_highlights_));
}

void AtlasMapWidget::update_changed_since_checkbox_label() {
  if (!changed_since_chk_) return;
  const QString lbl = QString::fromStdString(format_change_layers_label(change_highlights_));
  if (changed_since_chk_->text() != lbl) {
    changed_since_chk_->setText(lbl);
    position_hud();
  }
}

void AtlasMapWidget::set_buildings_enabled(bool enabled) {
  if (buildings_enabled_ == enabled) return;
  buildings_enabled_ = enabled;
  if (buildings_chk_ && buildings_chk_->isChecked() != enabled) {
    buildings_chk_->blockSignals(true);
    buildings_chk_->setChecked(enabled);
    buildings_chk_->blockSignals(false);
  }
  if (!enabled) {
    set_hovered_building_internal("", "");
  }
  rebuild_layout();
  emit buildings_layer_toggled(enabled);
  update();
}

void AtlasMapWidget::set_selected_building(const QString& region_id, const QString& building_id) {
  const std::string rid = region_id.trimmed().toStdString();
  const std::string bid = building_id.trimmed().toStdString();
  nudge_focus_building_ = !bid.empty();
  if (selected_building_region_id_ == rid && selected_building_id_ == bid) return;
  selected_building_region_id_ = rid;
  selected_building_id_ = bid;
  rebuild_layout();
  update();
}

void AtlasMapWidget::set_hovered_building(const QString& region_id, const QString& building_id) {
  set_hovered_building_internal(region_id.trimmed().toStdString(),
                                building_id.trimmed().toStdString());
}

void AtlasMapWidget::set_layers_popover_visible(bool visible) {
  if (!layers_popover_) return;
  layers_popover_->setVisible(visible && show_hud_);
  if (layers_btn_ && layers_btn_->isChecked() != (visible && show_hud_)) {
    layers_btn_->blockSignals(true);
    layers_btn_->setChecked(visible && show_hud_);
    layers_btn_->blockSignals(false);
  }
  position_hud();
}

bool AtlasMapWidget::layers_popover_visible() const {
  return layers_popover_ && layers_popover_->isVisible();
}

void AtlasMapWidget::set_tile_overlay_provider(TileOverlayProvider provider, bool replaces_plate) {
  tile_overlay_provider_ = std::move(provider);
  overlay_replaces_plate_ = replaces_plate && static_cast<bool>(tile_overlay_provider_);
  update();
}

Point2D AtlasMapWidget::current_uv(const std::string& pin_id) const {
  if (auto it = layout_opts_.uv_overrides.find(pin_id); it != layout_opts_.uv_overrides.end()) {
    return it->second;
  }
  if (const MapPin* pin = model_.find_pin(pin_id)) return Point2D{pin->u, pin->v};
  return Point2D{};
}

Point2D AtlasMapWidget::current_building_uv(const std::string& region_id,
                                            const std::string& building_id) const {
  const std::string key = building_override_key(region_id, building_id);
  if (auto it = building_uv_overrides_.find(key); it != building_uv_overrides_.end()) {
    return it->second;
  }
  if (const MapBuilding* b = model_.find_building(region_id, building_id)) {
    return Point2D{b->u, b->v};
  }
  return Point2D{};
}

void AtlasMapWidget::nudge_selected_by_plate_px(double dx, double dy) {
  const std::string id = layout_opts_.selected_pin_id;
  const MapPin* pin = model_.find_pin(id);
  if (!pin || plate_image_.isNull()) return;
  const Point2D uv = current_uv(id);
  const double u = std::clamp(uv.x + dx / plate_image_.width(), 0.0, 1.0);
  const double v = std::clamp(uv.y + dy / plate_image_.height(), 0.0, 1.0);
  layout_opts_.uv_overrides[id] = Point2D{u, v};
  rebuild_layout();
  update();
  emit pin_nudged(QString::fromStdString(id), u, v);
  emit nudge_finished(QString::fromStdString(id), uv.x, uv.y, u, v);
}

void AtlasMapWidget::nudge_selected_building_by_plate_px(double dx, double dy) {
  const std::string rid = selected_building_region_id_;
  const std::string bid = selected_building_id_;
  const MapBuilding* bldg = model_.find_building(rid, bid);
  if (!bldg || plate_image_.isNull()) return;
  const Point2D uv = current_building_uv(rid, bid);
  const double u = std::clamp(uv.x + dx / plate_image_.width(), 0.0, 1.0);
  const double v = std::clamp(uv.y + dy / plate_image_.height(), 0.0, 1.0);
  building_uv_overrides_[building_override_key(rid, bid)] = Point2D{u, v};
  rebuild_layout();
  update();
  const QString qrid = QString::fromStdString(rid);
  const QString qbid = QString::fromStdString(bid);
  emit building_nudged(qrid, qbid, u, v);
  emit building_nudge_finished(qrid, qbid, uv.x, uv.y, u, v);
}

void AtlasMapWidget::set_nudge_mode(bool enabled) {
  nudge_mode_ = enabled;
  if (enabled) {
    finish_animations_now();
  } else {
    dragging_nudge_ = false;
    nudging_is_building_ = false;
    nudging_pin_id_.clear();
    nudging_building_region_id_.clear();
    nudging_building_id_.clear();
  }
  setCursor(enabled ? Qt::CrossCursor : Qt::ArrowCursor);
  update();
}

void AtlasMapWidget::set_pin_uv_override(const QString& pin_id, double u, double v) {
  layout_opts_.uv_overrides[pin_id.toStdString()] =
      Point2D{std::clamp(u, 0.0, 1.0), std::clamp(v, 0.0, 1.0)};
  rebuild_layout();
  update();
}

void AtlasMapWidget::clear_pin_uv_overrides() {
  layout_opts_.uv_overrides.clear();
  building_uv_overrides_.clear();
  rebuild_layout();
  update();
}

void AtlasMapWidget::set_building_uv_override(const QString& region_id, const QString& building_id,
                                              double u, double v) {
  const std::string key =
      building_override_key(region_id.trimmed().toStdString(), building_id.trimmed().toStdString());
  building_uv_overrides_[key] = Point2D{std::clamp(u, 0.0, 1.0), std::clamp(v, 0.0, 1.0)};
  rebuild_layout();
  update();
}

void AtlasMapWidget::clear_building_uv_overrides() {
  building_uv_overrides_.clear();
  rebuild_layout();
  update();
}

void AtlasMapWidget::rebuild_layout(bool trigger_cluster_anim) {
  const int pw = !plate_image_.isNull() ? plate_image_.width() : model_.plate.width;
  const int ph = !plate_image_.isNull() ? plate_image_.height() : model_.plate.height;
  if (!plate_valid() || pw <= 0 || ph <= 0) {
    laid_out_.clear();
    laid_out_buildings_.clear();
    hover_card_visible_ = false;
    hover_card_rect_ = QRect();
    has_prev_layout_ = false;
    return;
  }

  // Record previous screen positions of pins/clusters for U0 §2 Causeway cluster fan-out/collapse.
  std::map<std::string, Point2D> prev_pos = last_pin_screen_pos_;
  const bool was_clustered = prev_causeway_clustered_;

  laid_out_ = layout_pins(model_.pins, view_, static_cast<double>(width()),
                          static_cast<double>(height()), pw, ph, layout_opts_);

  BuildingLayoutOptions b_opts;
  b_opts.enabled = buildings_enabled_;
  b_opts.nudge_mode = nudge_mode_;
  b_opts.undecided_only = layout_opts_.undecided_only;
  b_opts.search_query = layout_opts_.search_query;
  b_opts.selected_region_id = selected_building_region_id_;
  b_opts.selected_building_id = selected_building_id_;
  b_opts.hovered_region_id = hovered_building_region_id_;
  b_opts.hovered_building_id = hovered_building_id_;
  b_opts.uv_overrides = building_uv_overrides_;
  laid_out_buildings_ = layout_buildings(model_.pins, view_, static_cast<double>(width()),
                                         static_cast<double>(height()), pw, ph, b_opts);

  bool now_clustered = false;
  last_pin_screen_pos_.clear();
  for (const auto& it : laid_out_) {
    last_pin_screen_pos_[it.id] = Point2D{it.sx, it.sy};
    if (it.id == "causeway_island" && it.is_cluster) {
      now_clustered = true;
      for (const auto& mid : it.member_ids) {
        last_pin_screen_pos_[mid] = Point2D{it.sx, it.sy};
      }
    }
  }

  if (trigger_cluster_anim && has_prev_layout_ && animations_enabled_ && !nudge_mode_ &&
      was_clustered != now_clustered) {
    cluster_from_pos_.clear();
    for (const auto& it : laid_out_) {
      if (auto pit = prev_pos.find(it.id); pit != prev_pos.end()) {
        cluster_from_pos_[it.id] = pit->second;
      } else if (it.is_cluster && !it.member_ids.empty()) {
        if (auto mit = prev_pos.find(it.member_ids.front()); mit != prev_pos.end()) {
          cluster_from_pos_[it.id] = mit->second;
        }
      }
    }
    if (!cluster_from_pos_.empty() && cluster_anim_) {
      cluster_anim_->stop();
      cluster_fan_progress_ = 0.0;
      cluster_anim_->setDuration(kClusterFanAnimMs);
      cluster_anim_->start();
    }
  }
  prev_causeway_clustered_ = now_clustered;
  has_prev_layout_ = true;
}

}  // namespace rp::dashboard::atlas
