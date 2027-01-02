#include "atlas_map_widget.hpp"

#include "atlas_map_widget_detail.hpp"
#include "screens/atlas/common/atlas_style.hpp"
#include "screens/extract/player/flow_layout.hpp"

#include <QCheckBox>
#include <QEasingCurve>
#include <QFrame>
#include <QHBoxLayout>
#include <QLabel>
#include <QMetaObject>
#include <QPointer>
#include <QSlider>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <QVariantAnimation>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::atlas {

AtlasMapWidget::AtlasMapWidget(QWidget* parent) : QWidget(parent) {
  setMouseTracking(true);
  setFocusPolicy(Qt::StrongFocus);
  setMinimumSize(320, 220);
  setAttribute(Qt::WA_OpaquePaintEvent, true);

#ifdef RP_ATLAS_REPO_ROOT
  repo_root_ = QString::fromUtf8(RP_ATLAS_REPO_ROOT);
#endif
  data_root_ = default_data_root();

  // Interruptible U0 §2 animations (all snap 0 ms when animations_enabled_ == false).
  fly_anim_ = new QVariantAnimation(this);
  fly_anim_->setStartValue(0.0);
  fly_anim_->setEndValue(1.0);
  fly_anim_->setDuration(kFlyToAnimMs);
  fly_anim_->setEasingCurve(QEasingCurve::Linear);  // we apply pure ease_out_cubic()
  connect(fly_anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
    const double t = ease_out_cubic(val.toDouble());
    const int pw = !plate_image_.isNull() ? plate_image_.width() : model_.plate.width;
    const int ph = !plate_image_.isNull() ? plate_image_.height() : model_.plate.height;
    view_ = interpolate_map_view(fly_start_view_, fly_target_view_,
                                 static_cast<double>(width()), static_cast<double>(height()),
                                 pw, ph, t);
    rebuild_layout(/*trigger_cluster_anim=*/true);
    update_hud_label();
    update();
    emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
  });

  hover_anim_ = new QVariantAnimation(this);
  hover_anim_->setStartValue(0.0);
  hover_anim_->setEndValue(1.0);
  hover_anim_->setDuration(kHoverCardAnimMs);
  hover_anim_->setEasingCurve(QEasingCurve::Linear);
  connect(hover_anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
    hover_anim_progress_ = ease_out_cubic(val.toDouble());
    update();
  });

  cluster_anim_ = new QVariantAnimation(this);
  cluster_anim_->setStartValue(0.0);
  cluster_anim_->setEndValue(1.0);
  cluster_anim_->setDuration(kClusterFanAnimMs);
  cluster_anim_->setEasingCurve(QEasingCurve::Linear);
  connect(cluster_anim_, &QVariantAnimation::valueChanged, this, [this](const QVariant& val) {
    cluster_fan_progress_ = ease_out_cubic(val.toDouble());
    update();
  });
  connect(cluster_anim_, &QVariantAnimation::finished, this, [this]() {
    cluster_fan_progress_ = 1.0;
    cluster_from_pos_.clear();
    update();
  });

  pulse_timer_ = new QTimer(this);
  pulse_timer_->setInterval(33);
  connect(pulse_timer_, &QTimer::timeout, this, [this]() {
    const bool has_changed_glow = changed_since_enabled_ && !change_highlights_.empty();
    if (!animations_enabled_ || (layout_opts_.selected_pin_id.empty() && !has_changed_glow) ||
        !plate_valid()) {
      pulse_timer_->stop();
      selection_pulse_alpha_ = 0.92;
      return;
    }
    const double ms = static_cast<double>(pulse_clock_.elapsed() % kSelectionPulsePeriodMs);
    const double half = kSelectionPulsePeriodMs * 0.5;
    const double phase = (ms <= half) ? (ms / half) : (2.0 - ms / half);
    selection_pulse_alpha_ = 0.55 + 0.45 * ease_in_out_sine(phase);
    update();
  });

  nav_motion_timer_ = new QTimer(this);
  nav_motion_timer_->setInterval(16);
  connect(nav_motion_timer_, &QTimer::timeout, this, &AtlasMapWidget::step_nav_motion);
  smooth_zoom_.sync(view_.zoom);

  // Compact top-right zoom + Layers HUD (CPU-only child widgets, accessible & clickable).
  hud_bar_ = new QWidget(this);
  hud_bar_->setObjectName("atlasZoomHud");
  set_style(hud_bar_, QStringLiteral(
      "#atlasZoomHud { background: @surface; border: 1px solid @border_strong; "
      "border-radius: @radius_sm; }"
      "QToolButton { background: @button_bg; color: @button_text; border: 1px solid @button_border; "
      "border-radius: @radius_xs; padding: @space_xxs @space_sm; font-weight: 600; }"
      "QToolButton:hover { background: @button_hover; border-color: @accent; }"
      "QToolButton:checked { background: @selection_bg; color: @selection_text; }"
      "QToolButton:focus { border-color: @accent; }"
      "QToolButton:disabled { background: @disabled_bg; color: @disabled_text; }"
      "QLabel { background: transparent; color: @text; padding: 0 @space_sm; font-weight: 600; }"));

  auto* hud_layout = new extract::FlowLayout(hud_bar_, 3, 3);
  ui::theme_flow_gaps(hud_bar_, hud_layout, "3", "3");
  ui::theme_gaps(hud_bar_, hud_layout, "space_xxs", {"space_sm", "space_xs"});

  zoom_out_btn_ = new QToolButton(hud_bar_);
  zoom_out_btn_->setText("-");
  zoom_out_btn_->setToolTip("Zoom out (-)");
  zoom_out_btn_->setAccessibleName("Atlas Zoom Out");
  connect(zoom_out_btn_, &QToolButton::clicked, this, &AtlasMapWidget::zoom_out);

  zoom_label_ = new QLabel(format_zoom_hud_text(view_.zoom, current_zoom_level_), hud_bar_);
  zoom_label_->setAlignment(Qt::AlignCenter);
  zoom_label_->setMinimumWidth(92);
  zoom_label_->setToolTip(
      "Active zoom tier and magnification (World < 1.35x · Region 1.35x+ · District 2.8x+ · "
      "Street 5.0x+ · Scene 7.2x+)");

  zoom_in_btn_ = new QToolButton(hud_bar_);
  zoom_in_btn_->setText("+");
  zoom_in_btn_->setToolTip("Zoom in (+)");
  zoom_in_btn_->setAccessibleName("Atlas Zoom In");
  connect(zoom_in_btn_, &QToolButton::clicked, this, &AtlasMapWidget::zoom_in);

  fit_btn_ = new QToolButton(hud_bar_);
  fit_btn_->setText("Fit");
  fit_btn_->setToolTip("Fit map to viewport (0 / Home)");
  fit_btn_->setAccessibleName("Atlas Fit Map");
  connect(fit_btn_, &QToolButton::clicked, this, &AtlasMapWidget::fit_to_window);

  street_view_btn_ = new QToolButton(hud_bar_);
  street_view_btn_->setObjectName("atlasHudStreetViewBtn");
  street_view_btn_->setText("Street");
  street_view_btn_->setToolTip(
      "Enter 3D Street View for the selected or nearest region (same as zooming past 7.2x)");
  street_view_btn_->setAccessibleName("Atlas Enter Street View");
  connect(street_view_btn_, &QToolButton::clicked, this, &AtlasMapWidget::request_enter_scene);

  layers_btn_ = new QToolButton(hud_bar_);
  layers_btn_->setText("Layers");
  layers_btn_->setCheckable(true);
  layers_btn_->setToolTip("Toggle Region Art, Buildings & Pin Portrait layers (Esc to close)");
  layers_btn_->setAccessibleName("Atlas Map Layers");
  connect(layers_btn_, &QToolButton::toggled, this, &AtlasMapWidget::set_layers_popover_visible);

  hud_layout->addWidget(zoom_out_btn_);
  hud_layout->addWidget(zoom_label_);
  hud_layout->addWidget(zoom_in_btn_);
  hud_layout->addWidget(fit_btn_);
  hud_layout->addWidget(street_view_btn_);
  hud_layout->addWidget(layers_btn_);
  hud_bar_->adjustSize();
  update_hud_label();

  // Floating Layers Popover (U0 §5.2: Region Art, Portraits on Pins, Locked Confidence Rings, Opacity).
  layers_popover_ = new QFrame(this);
  layers_popover_->setObjectName("atlasLayersPopover");
  set_style(layers_popover_, QStringLiteral(
      "#atlasLayersPopover { background: @surface; border: 1px solid @border_strong; "
      "border-radius: @radius_md; }"
      "QCheckBox { background: transparent; color: @text; spacing: @space_sm; font-size: @fs_small; }"
      "QCheckBox:disabled { color: @disabled_text; }"
      "QLabel { background: transparent; color: @text_secondary; font-size: @fs_caption; }"));
  layers_popover_->setVisible(false);

  auto* pop_l = new QVBoxLayout(layers_popover_);
  ui::theme_gaps(layers_popover_, pop_l, "space_sm", {"space_lg", "space_md"});

  auto* pop_title = new QLabel("MAP LAYERS", layers_popover_);
  set_style(pop_title, QStringLiteral("color: @text; font-weight: 700; font-size: @fs_caption;"));
  pop_l->addWidget(pop_title);

  region_art_chk_ = new QCheckBox("Region Art Layer", layers_popover_);
  region_art_chk_->setChecked(region_art_enabled_);
  connect(region_art_chk_, &QCheckBox::toggled, this, &AtlasMapWidget::set_region_art_enabled);
  pop_l->addWidget(region_art_chk_);

  buildings_chk_ = new QCheckBox("Buildings (1.8x+)", layers_popover_);
  buildings_chk_->setChecked(buildings_enabled_);
  buildings_chk_->setToolTip("Fade in building type icons & sprites cleanly from 1.6x (readable at 1.8x+).");
  connect(buildings_chk_, &QCheckBox::toggled, this, &AtlasMapWidget::set_buildings_enabled);
  pop_l->addWidget(buildings_chk_);

  pin_portraits_chk_ = new QCheckBox("Portraits on Pins", layers_popover_);
  pin_portraits_chk_->setChecked(layout_opts_.show_pin_portraits);
  connect(pin_portraits_chk_, &QCheckBox::toggled, this,
          &AtlasMapWidget::set_pin_portraits_enabled);
  pop_l->addWidget(pin_portraits_chk_);

  changed_since_chk_ = new QCheckBox("Changed since…", layers_popover_);
  changed_since_chk_->setChecked(changed_since_enabled_);
  changed_since_chk_->setToolTip(
      "Highlight pins and buildings whose lore changed since the chosen ref in the Changes tab "
      "(#303).");
  connect(changed_since_chk_, &QCheckBox::toggled, this,
          &AtlasMapWidget::set_changed_since_enabled);
  pop_l->addWidget(changed_since_chk_);

  confidence_locked_chk_ = new QCheckBox("Confidence Rings (Locked)", layers_popover_);
  confidence_locked_chk_->setChecked(true);
  confidence_locked_chk_->setEnabled(false);
  confidence_locked_chk_->setToolTip("Confidence styling cannot be turned off (Roadmap Rule 3).");
  pop_l->addWidget(confidence_locked_chk_);

  auto* op_row = new QHBoxLayout();
  ui::theme_gaps(layers_popover_, op_row, nullptr, {"0", "space_xs", "0", "0"});
  auto* op_cap = new QLabel("Region Art Opacity:", layers_popover_);
  region_opacity_label_ = new QLabel("80%", layers_popover_);
  set_style(region_opacity_label_, QStringLiteral("color: @text; font-weight: 600;"));
  op_row->addWidget(op_cap, 1);
  op_row->addWidget(region_opacity_label_);
  pop_l->addLayout(op_row);

  region_opacity_slider_ = new QSlider(Qt::Horizontal, layers_popover_);
  region_opacity_slider_->setRange(0, 100);
  region_opacity_slider_->setValue(80);
  region_opacity_slider_->setAccessibleName("Region Art Opacity");
  connect(region_opacity_slider_, &QSlider::valueChanged, this, [this](int pct) {
    set_region_art_opacity(static_cast<double>(pct) / 100.0);
  });
  pop_l->addWidget(region_opacity_slider_);

  auto* rule_note = new QLabel("Confidence styling always stays visible (Rule 3).", layers_popover_);
  rule_note->setWordWrap(true);
  pop_l->addWidget(rule_note);

  layers_popover_->setMinimumWidth(232);
  layers_popover_->adjustSize();
  // Both overlays are positioned outside a layout. Re-anchor them after
  // their children have taken up new font sizes and density.
  ui::follow_theme(this, QStringLiteral("atlasOverlayPosition"), [this] {
    QTimer::singleShot(0, this, [this] { position_hud(); });
  });
}

AtlasMapWidget::~AtlasMapWidget() {
  load_generation_.fetch_add(1);
  art_generation_.fetch_add(1);
  portrait_generation_.fetch_add(1);
  if (loader_thread_.joinable()) loader_thread_.join();
  if (art_thread_.joinable()) art_thread_.join();
}

bool AtlasMapWidget::set_index_json(const std::string& json_text, std::string* error_out) {
  AtlasMapModel m;
  if (!parse_lore_index_json(json_text, m, error_out)) return false;
  set_model(std::move(m));
  return true;
}

bool AtlasMapWidget::set_world_map_json(const std::string& json_text, std::string* error_out) {
  AtlasMapModel m;
  if (!parse_world_map_json(json_text, m, error_out)) return false;
  set_model(std::move(m));
  return true;
}

bool AtlasMapWidget::set_atlas_json(const std::string& json_text, std::string* error_out) {
  AtlasMapModel m;
  if (!parse_atlas_json(json_text, m, error_out)) return false;
  set_model(std::move(m));
  return true;
}

void AtlasMapWidget::set_model(AtlasMapModel model) {
  model_ = std::move(model);
  if (!plate_image_.isNull() && !plate_validation_.actual_sha256.empty()) {
    const PlateValidation prev = plate_validation_;
    plate_validation_ = validate_plate_metadata(
        model_.plate, plate_validation_.actual_sha256, plate_image_.width(), plate_image_.height());
    if (prev.ok != plate_validation_.ok || prev.reason != plate_validation_.reason) {
      emit plate_validation_changed(plate_validation_.ok,
                                    QString::fromStdString(plate_validation_.reason));
    }
  }
  load_region_assets_async();
  rebuild_layout();
  update();
}

#if defined(RP_ATLAS_MAP_HAS_API_CLIENT) && RP_ATLAS_MAP_HAS_API_CLIENT
void AtlasMapWidget::set_api_client(rp::dashboard::ApiClient* api) {
  api_ = api;
  clear_portrait_cache();
  update();
}
#endif

void AtlasMapWidget::set_portrait_fetcher(PortraitFetcher fetcher) {
  portrait_fetcher_ = std::move(fetcher);
  clear_portrait_cache();
  update();
}

void AtlasMapWidget::set_repo_root(const QString& repo_root) {
  if (repo_root_ == repo_root) return;
  repo_root_ = repo_root;
  load_region_assets_async();
  clear_portrait_cache();
  update();
}

void AtlasMapWidget::set_data_root(const QString& data_root) {
  if (data_root_ == data_root) return;
  data_root_ = data_root;
  load_region_assets_async();
  update();
}

void AtlasMapWidget::set_portrait_image(const QString& character_id, const QImage& image,
                                        bool for_safe_mode) {
  const std::string cid = character_id.trimmed().toLower().toStdString();
  const QString key = portrait_cache_key(cid, for_safe_mode);
  portrait_in_flight_.remove(key);
  if (image.isNull()) {
    portrait_cache_.remove(key);
  } else {
    portrait_cache_.insert(key, crop_portrait_square(image, 76));
  }
  update();
}

void AtlasMapWidget::set_region_art_image(const QString& region_id, const QImage& image) {
  const QString rid = region_id.trimmed().toLower();
  if (image.isNull()) {
    custom_region_art_.remove(rid);
    region_vignette_cache_.remove(rid);
    region_vignette_desat_.remove(rid);
  } else {
    custom_region_art_.insert(rid, image);
    const QImage feathered = feather_region_vignette(image, 256);
    region_vignette_cache_.insert(rid, feathered);
    region_vignette_desat_.insert(rid, desaturate_image(feathered, 0.55));
  }
  update();
}

QString AtlasMapWidget::building_cache_key(const std::string& region_id,
                                           const std::string& building_id) {
  return QString::fromStdString(region_id) + "/" + QString::fromStdString(building_id);
}

void AtlasMapWidget::set_building_sprite_image(const QString& region_id, const QString& building_id,
                                               const QImage& image) {
  const QString key =
      building_cache_key(region_id.trimmed().toLower().toStdString(),
                         building_id.trimmed().toLower().toStdString());
  if (image.isNull()) {
    custom_building_sprites_.remove(key);
    building_sprite_cache_.remove(key);
    building_sprite_desat_.remove(key);
  } else {
    custom_building_sprites_.insert(key, image);
    const QImage scaled =
        image.scaled(96, 96, Qt::KeepAspectRatio, Qt::SmoothTransformation)
            .convertToFormat(QImage::Format_ARGB32_Premultiplied);
    building_sprite_cache_.insert(key, scaled);
    building_sprite_desat_.insert(key, desaturate_image(scaled, 0.55));
  }
  update();
}

void AtlasMapWidget::clear_portrait_cache() {
  portrait_generation_.fetch_add(1);
  portrait_cache_.clear();
  portrait_in_flight_.clear();
}

void AtlasMapWidget::report_plate_unavailable(int expected_width, int expected_height,
                                              const std::string& expected_sha256,
                                              const std::string& reason) {
  const uint64_t gen = load_generation_.fetch_add(1) + 1;
  if (loader_thread_.joinable()) loader_thread_.join();
  PlateValidation val;
  val.ok = false;
  val.reason = reason.empty() ? "No validated locked map plate loaded." : reason;
  val.expected_width = expected_width;
  val.expected_height = expected_height;
  val.expected_sha256 = expected_sha256;
  apply_plate_result(gen, val, QImage());
}

void AtlasMapWidget::set_plate_path_async(const QString& file_path) {
  const uint64_t gen = load_generation_.fetch_add(1) + 1;
  if (loader_thread_.joinable()) loader_thread_.join();
  plate_loading_ = true;
  update();

  const PlateSpec expected = model_.plate;
  const std::string path_std = file_path.toStdString();
  QPointer<AtlasMapWidget> self(this);

  loader_thread_ = std::thread([self, gen, expected, path_std]() {
    PlateValidation val = validate_plate_file(expected, path_std);
    QImage img;
    if (!path_std.empty()) {
      img.load(QString::fromStdString(path_std));
      if (img.isNull() && val.ok) {
        val.ok = false;
        val.reason = "Failed to decode plate image: " + path_std + "; refusing to draw pins.";
      }
    }
    if (!self) return;
    QMetaObject::invokeMethod(
        self,
        [self, gen, val = std::move(val), img = std::move(img)]() mutable {
          if (!self) return;
          self->apply_plate_result(gen, val, std::move(img));
        },
        Qt::QueuedConnection);
  });
}

void AtlasMapWidget::load_plate_direct(const QImage& image, const std::string& sha256_hex) {
  const uint64_t gen = load_generation_.fetch_add(1) + 1;
  if (loader_thread_.joinable()) loader_thread_.join();
  PlateValidation val =
      validate_plate_metadata(model_.plate, sha256_hex, image.width(), image.height());
  if (image.isNull()) {
    val.ok = false;
    val.reason = "Empty plate image; refusing to draw pins.";
  }
  apply_plate_result(gen, val, image);
}

void AtlasMapWidget::apply_plate_result(uint64_t gen, const PlateValidation& validation,
                                        QImage image) {
  if (gen != load_generation_.load()) return;
  plate_loading_ = false;
  plate_image_ = std::move(image);
  // The index can change while the worker hashes the plate. Check the decoded image
  // against the current model, preserving file and decode failures from the worker.
  if (!plate_image_.isNull() && !validation.actual_sha256.empty()) {
    plate_validation_ = validate_plate_metadata(
        model_.plate, validation.actual_sha256, plate_image_.width(), plate_image_.height());
  } else {
    plate_validation_ = validation;
  }

  if (!has_fitted_once_ && !plate_image_.isNull() && width() > 0 && height() > 0) {
    view_ = fit_view(static_cast<double>(width()), static_cast<double>(height()),
                     plate_image_.width(), plate_image_.height(), 18.0);
    has_fitted_once_ = true;
    rebuild_layout();
    update_hud_label();
    update();
    emit view_changed(view_.zoom, view_.pan_x, view_.pan_y);
  } else {
    rebuild_layout();
    update_hud_label();
    update();
  }

  sync_selection_pulse_timer();
  emit plate_validation_changed(plate_validation_.ok,
                                QString::fromStdString(plate_validation_.reason));
  emit plate_load_finished(plate_valid());
}

}  // namespace rp::dashboard::atlas
