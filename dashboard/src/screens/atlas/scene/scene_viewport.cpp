// Qt 6 Widgets street-scene viewport for Maps-style continuous zoom (Lane 21), with
// lane-30 placement and real GLB buildings drawn through the same QPainter projection.
// This part: construction, overlay bar, inputs from the shell and camera commands.
#include "scene_viewport.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDebug>
#include <QFontMetrics>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QLabel>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QNativeGestureEvent>
#include <QPainter>
#include <QPen>
#include <QPointer>
#include <QPolygonF>
#include <QPushButton>
#include <QResizeEvent>
#include <QTimer>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstdlib>
#include <filesystem>
#include <limits>

#include "screens/atlas/buildings/atlas_building_model.hpp"

#include "screens/atlas/common/atlas_style.hpp"
#include "scene_viewport_detail.hpp"

namespace rp::dashboard::atlas_scene {

namespace {

using namespace detail_scene_viewport;

namespace ab = rp::dashboard::atlas_buildings;

}  // namespace

AtlasSceneViewport::AtlasSceneViewport(QWidget* parent)
    : QWidget(parent),
      data_root_(ab::resolve_default_data_root()),
      override_root_(ab::resolve_models_override_root()) {
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  setMinimumSize(320, 240);
  build_overlay_bar();
  rebuild_breadcrumbs();
  update_focus_controls();
  update_hud_toggle_style();
  update_hud_labels();
}

void AtlasSceneViewport::build_overlay_bar() {
  auto* outer = new QVBoxLayout(this);
  ui::theme_gaps(this, outer, "space_sm", {"space_md"});

  top_bar_ = new QFrame(this);
  set_overlay_style(top_bar_, bar_style(), QStringLiteral("rgba(24, 17, 13, 224)"));
  auto* bar_l = new QHBoxLayout(top_bar_);
  ui::theme_gaps(top_bar_, bar_l, "space_sm", {"space_md", "space_xs"});

  auto* crumb_host = new QWidget(top_bar_);
  atlas::set_style(crumb_host, QStringLiteral("background: transparent; border: none;"));
  breadcrumb_layout_ = new QHBoxLayout(crumb_host);
  ui::theme_gaps(crumb_host, breadcrumb_layout_, "space_xs", {"0"});
  bar_l->addWidget(crumb_host, 1);

  focus_prev_btn_ = new QPushButton(QStringLiteral("‹"), top_bar_);
  atlas::set_style(focus_prev_btn_, compact_nav_style());
  focus_prev_btn_->setToolTip(QStringLiteral("Previous building ([)"));
  focus_btn_ = new QPushButton(QStringLiteral("Focus"), top_bar_);
  focus_btn_->setToolTip(QStringLiteral("Focus selected or next building ([ / ])"));
  focus_next_btn_ = new QPushButton(QStringLiteral("›"), top_bar_);
  atlas::set_style(focus_next_btn_, compact_nav_style());
  focus_next_btn_->setToolTip(QStringLiteral("Next building (])"));

  hud_btn_ = new QPushButton(QStringLiteral("HUD"), top_bar_);
  hud_btn_->setToolTip(QStringLiteral("Toggle technical HUD (I)"));
  mode_btn_ = new QPushButton(QStringLiteral("Mode: Orbit"), top_bar_);
  mode_btn_->setToolTip(QStringLiteral("Toggle Walk / Orbit camera (Tab)"));
  reset_btn_ = new QPushButton(QStringLiteral("Reset"), top_bar_);
  reset_btn_->setToolTip(QStringLiteral("Frame all buildings (F / R)"));
  link_btn_ = new QPushButton(QStringLiteral("Copy Link"), top_bar_);
  link_btn_->setToolTip(QStringLiteral("Copy scene deep-link URI"));

  bar_l->addWidget(focus_prev_btn_);
  bar_l->addWidget(focus_btn_);
  bar_l->addWidget(focus_next_btn_);
  bar_l->addWidget(hud_btn_);
  bar_l->addWidget(mode_btn_);
  bar_l->addWidget(reset_btn_);
  bar_l->addWidget(link_btn_);
  outer->addWidget(top_bar_);

  outer->addStretch(1);

  hud_label_ = new QLabel(this);
  set_overlay_style(hud_label_, hud_style(), QStringLiteral("rgba(24, 17, 13, 212)"));
  outer->addWidget(hud_label_, 0, Qt::AlignLeft | Qt::AlignBottom);

  connect(focus_prev_btn_, &QPushButton::clicked, this, [this]() { cycle_focused_site(-1); });
  connect(focus_next_btn_, &QPushButton::clicked, this, [this]() { cycle_focused_site(1); });
  connect(focus_btn_, &QPushButton::clicked, this, [this]() {
    if (!selected_site_id_.isEmpty() && focus_site(selected_site_id_.toStdString())) return;
    cycle_focused_site(1);
  });
  connect(hud_btn_, &QPushButton::clicked, this, [this]() { set_hud_visible(!hud_visible_); });
  connect(mode_btn_, &QPushButton::clicked, this, &AtlasSceneViewport::toggle_camera_mode);
  connect(reset_btn_, &QPushButton::clicked, this, &AtlasSceneViewport::reset_camera);
  connect(link_btn_, &QPushButton::clicked, this, [this]() {
    const QString uri = current_deep_link();
    if (QClipboard* cb = QApplication::clipboard()) {
      cb->setText(uri);
    }
    emit deep_link_copied(uri);
    const int seq = ++copy_feedback_seq_;
    link_btn_->setText(QStringLiteral("Copied!"));
    set_overlay_style(link_btn_, active_pill_style());
    QPointer<AtlasSceneViewport> self(this);
    QTimer::singleShot(1500, this, [self, seq]() {
      if (!self || self->copy_feedback_seq_ != seq) return;
      self->link_btn_->setText(QStringLiteral("Copy Link"));
      set_overlay_style(self->link_btn_, QString());
    });
  });
}

void AtlasSceneViewport::rebuild_breadcrumbs() {
  breadcrumbs_ = build_breadcrumbs(
      detail_level_,
      region_name_.isEmpty() ? region_id_.toStdString() : region_name_.toStdString(),
      district_label_.toStdString(), u_, v_, thresholds_);
  while (QLayoutItem* item = breadcrumb_layout_->takeAt(0)) {
    delete item->widget();
    delete item;
  }
  for (size_t i = 0; i < breadcrumbs_.size(); ++i) {
    if (i > 0) {
      auto* sep = new QLabel(QStringLiteral("›"), top_bar_);
      breadcrumb_layout_->addWidget(sep);
    }
    const BreadcrumbItem& bc = breadcrumbs_[i];
    auto* btn = new QPushButton(QString::fromStdString(bc.label), top_bar_);
    btn->setEnabled(!bc.current);
    if (bc.current) {
      set_overlay_style(btn, active_pill_style());
    }
    const AtlasZoomLevel lvl = bc.level;
    const double target_z = bc.target_zoom;
    connect(btn, &QPushButton::clicked, this, [this, lvl, target_z]() {
      emit breadcrumb_clicked(static_cast<int>(lvl), target_z);
      if (lvl != AtlasZoomLevel::Scene) {
        emit exit_to_map_requested(target_z);
      }
    });
    breadcrumb_layout_->addWidget(btn);
  }
  breadcrumb_layout_->addStretch(1);
}

int AtlasSceneViewport::placed_building_count() const {
  int n = 0;
  for (const auto& s : sites_) {
    if (s.placed) ++n;
  }
  return n;
}

void AtlasSceneViewport::set_repo_root(std::filesystem::path repo_root) {
  repo_root_ = std::move(repo_root);
  if (!sites_overridden_) {
    reload_placements();
  } else {
    refresh_layout();  // the repo root is also a GLB discovery root
    keep_walk_eye_clear();
  }
  update_hud_labels();
  update();
}

void AtlasSceneViewport::set_world_map_path(std::filesystem::path world_map) {
  world_map_path_ = std::move(world_map);
  if (!sites_overridden_) reload_placements();
  update_hud_labels();
  update();
}

void AtlasSceneViewport::set_sites(std::vector<BuildingSite> sites) {
  sites_overridden_ = true;
  sites_ = std::move(sites);
  // A footprint the caller gave is kept for sites without model evidence (kind otherwise).
  fallback_footprints_.clear();
  for (const auto& s : sites_) {
    const bool given = s.footprint.is_set();
    Footprint fb = s.footprint;
    if (!given) {
      const Footprint k = footprint_for_kind(s.kind);
      fb = footprint_from_size(k.east_m, k.south_m, k.height_m, s.yaw_deg);
    }
    fallback_footprints_.push_back(fb);
  }
  place_buildings(sites_, u_, v_);
  prune_selection_and_hover();
  refresh_layout();
  frame_location();
  update_focus_controls();
  update_hud_labels();
  update();
}

void AtlasSceneViewport::set_data_root(std::filesystem::path data_root) {
  data_root_ = std::move(data_root);
  relayout_and_show();
}

void AtlasSceneViewport::set_models_override_root(std::filesystem::path override_root) {
  override_root_ = std::move(override_root);
  relayout_and_show();
}

void AtlasSceneViewport::set_plots_override_root(std::filesystem::path override_root) {
  plots_override_root_ = std::move(override_root);
  relayout_and_show();
}

void AtlasSceneViewport::resizeEvent(QResizeEvent* event) {
  QWidget::resizeEvent(event);
  update_hud_labels();  // the overlap line is fitted to the width
}

void AtlasSceneViewport::enter_location(const QString& region_id,
                                        const QString& region_name,
                                        double u,
                                        double v,
                                        double zoom,
                                        const QString& district_label) {
  region_id_ = region_id;
  region_name_ = region_name;
  district_label_ = district_label;
  u_ = u;
  v_ = v;
  entry_zoom_ = zoom;
  detail_level_ = AtlasZoomLevel::Scene;
  reload_placements();
  frame_location();  // after the model footprints and the street corner are final
  rebuild_breadcrumbs();
  update_hud_labels();
  if (lod_hook_) {
    lod_hook_(AtlasZoomLevel::Scene, lod_for_level(AtlasZoomLevel::Scene, zoom, thresholds_), zoom);
  }
  update();
}

void AtlasSceneViewport::apply_deep_link(const SceneLocationLink& link,
                                         const QString& region_name) {
  enter_location(QString::fromStdString(link.region_id),
                 region_name.isEmpty() ? QString::fromStdString(link.region_id) : region_name,
                 link.u, link.v, link.zoom);
  // The link's own view wins over the default framing (target stays on the framed group).
  camera_.mode = link.camera_mode;
  camera_.yaw_deg = link.yaw_deg;
  camera_.pitch_deg = link.pitch_deg;
  camera_.distance = link.distance;
  // Walk: the link's eye position when it is outside every footprint, else the street
  // corner (never the fixed default spot, which real-size buildings now cover).
  place_walk_eye(&link);
  // enter_location asked for levels at the default framing, which is never shown here.
  lod_levels_.reset(sites_.size());
  update_hud_labels();
  update();
}

SceneLocationLink AtlasSceneViewport::current_location_link() const {
  SceneLocationLink link;
  link.region_id = region_id_.toStdString();
  link.u = u_;
  link.v = v_;
  link.level = AtlasZoomLevel::Scene;
  link.zoom = entry_zoom_;
  link.camera_mode = camera_.mode;
  link.yaw_deg = camera_.yaw_deg;
  link.pitch_deg = camera_.pitch_deg;
  link.distance = camera_.distance;
  if (camera_.mode == CameraMode::Walk) {
    link.has_walk_pos = true;
    link.walk_x = camera_.walk_pos.x;
    link.walk_z = camera_.walk_pos.z;
  }
  return link;
}

QString AtlasSceneViewport::current_deep_link() const {
  return QString::fromStdString(format_scene_deep_link(current_location_link()));
}

void AtlasSceneViewport::set_camera_mode(CameraMode mode) {
  if (camera_.mode == mode) return;
  camera_.set_mode(mode);
  update_hud_labels();
  emit camera_mode_changed(static_cast<int>(camera_.mode));
  update();
}

void AtlasSceneViewport::toggle_camera_mode() {
  camera_.toggle_mode();
  update_hud_labels();
  emit camera_mode_changed(static_cast<int>(camera_.mode));
  update();
}

void AtlasSceneViewport::reset_camera() {
  camera_.reset();
  apply_framing(home_framing_);
  place_walk_eye(nullptr);  // camera_.reset() put it on the old fixed spot (0, 1.7, 14)
  update_hud_labels();
  emit camera_mode_changed(static_cast<int>(camera_.mode));
  update();
}

void AtlasSceneViewport::set_lod_hook(LodCallback cb) {
  lod_hook_ = std::move(cb);
}

}  // namespace rp::dashboard::atlas_scene
