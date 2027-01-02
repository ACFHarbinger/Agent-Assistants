// AtlasBuildingViewerWindow construction and widget layout.
#include "screens/atlas/buildings/atlas_building_viewer.hpp"

#include <QCloseEvent>
#include <QColor>
#include <QComboBox>
#include <QDir>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQuickWidget>
#include <QScrollArea>
#include <QShortcut>
#include <QSignalBlocker>
#include <QUrl>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <cstring>
#include <mutex>
#include <utility>
#include <vector>

#include "screens/atlas/buildings/atlas_building_viewer_detail.hpp"
#include "screens/atlas/common/atlas_style.hpp"

static void init_atlas_buildings_resources() { Q_INIT_RESOURCE(atlas_buildings); }

namespace rp::dashboard::atlas_buildings {

namespace {

using namespace detail_building_viewer;

QString nav_icon_btn_style() {
  return QStringLiteral(
      "QPushButton { background: @surface_alt; color: @text_secondary; border: 1px solid @border; "
      "border-radius: @radius_xs; padding: 0; min-width: @space_xxxl; min-height: @space_xxxl; "
      "font-size: @fs_small; font-weight: 700; }"
      "QPushButton:hover { background: @surface_hover; border-color: @accent; color: @text; }"
      "QPushButton:disabled { color: @disabled_text; border-color: @border; background: @disabled_bg; }");
}

}  // namespace

// ===========================================================================
// AtlasBuildingViewerWindow
// ===========================================================================
AtlasBuildingViewerWindow::AtlasBuildingViewerWindow(QWidget* parent)
    : QWidget(parent, Qt::Window),
      data_root_(resolve_default_data_root()),
      override_root_(resolve_models_override_root()) {
  init_atlas_buildings_resources();
  setWindowTitle(QStringLiteral("Rogue Play Atlas — 3D Building Viewer (glTF)"));
  resize(ui::theme_scaled_size(this, {1180, 740}));
  setMinimumSize(760, 500);

  controller_ = new BuildingViewerController(this);
  connect(controller_, &BuildingViewerController::shading_changed, this,
          [this]() { sync_controls(); });
  connect(controller_, &BuildingViewerController::motion_changed, this,
          [this]() { sync_controls(); });
  connect(controller_, &BuildingViewerController::model_changed, this,
          [this]() { sync_controls(); });
  connect(controller_, &BuildingViewerController::view_preset_changed, this,
          [this]() { sync_controls(); });

  build_ui();
  setup_shortcuts();
  sync_controls();
}

AtlasBuildingViewerWindow::~AtlasBuildingViewerWindow() {
  if (quick_widget_) {
    quick_widget_->setSource(QUrl());
  }
}

// Staged manifests need no world-map pin. Read only the chosen catalog on demand.
void AtlasBuildingViewerWindow::refresh_preview_folders() {
  const QSignalBlocker blocker(preview_folders_);
  preview_folders_->clear();
  if (!override_root_.empty()) {
    const QDir root(QString::fromStdString(override_root_.string()));
    const auto dirs = root.entryList(QDir::Dirs | QDir::NoDotAndDotDot | QDir::NoSymLinks);
    for (const auto& id : dirs) {
      if (sanitize_slug(id.toStdString()) != id.toStdString()) continue;
      const QDir folder(root.filePath(id));
      const auto manifests = folder.entryList(
          {QStringLiteral("buildings.json"), QStringLiteral("manifest.json")},
          QDir::Files | QDir::NoSymLinks | QDir::Readable);
      if (manifests.isEmpty()) continue;
      preview_folders_->addItem(QString::fromStdString(humanize_slug(id.toStdString())), id);
    }
  }
  preview_folders_->setCurrentIndex(preview_folders_->findData(active_region_id()));
  preview_folders_->setVisible(preview_folders_->count() > 0);
}

void AtlasBuildingViewerWindow::build_ui() {
  setObjectName(QStringLiteral("AtlasBuildingViewerWindow"));
  atlas::set_style(this, QStringLiteral(
      "QWidget#AtlasBuildingViewerWindow { background: @bg; color: @text; }"));

  auto* outer = new QHBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  outer->setSpacing(0);

  // --- Left Region Buildings Sidebar (matches U0 mockup 05) ---
  auto* sidebar = new QFrame(this);
  sidebar->setFixedWidth(285);
  sidebar->setObjectName(QStringLiteral("AtlasBuildingSidebar"));
  atlas::set_style(sidebar, QStringLiteral(
      "QFrame#AtlasBuildingSidebar { background: @bg_sidebar; border-right: 1px solid @border; }"));
  auto* side_lay = new QVBoxLayout(sidebar);
  ui::theme_gaps(sidebar, side_lay, "space_md", {"space_xl"});

  auto* kicker = new QLabel(QStringLiteral("ATLAS  ·  LOCAL MODELS"), sidebar);
  atlas::set_style(kicker, QStringLiteral(
      "color: @accent; font-size: @fs_micro; font-weight: 700; letter-spacing: 0.6px; border: none;"));
  side_lay->addWidget(kicker);

  auto* title_row = new QHBoxLayout();
  title_row->setContentsMargins(0, 0, 0, 0);
  ui::theme_gaps(sidebar, title_row, "space_xs");

  region_title_lbl_ = new QLabel(QStringLiteral("Select a Region"), sidebar);
  region_title_lbl_->setWordWrap(true);
  atlas::set_style(region_title_lbl_, QStringLiteral("color: @text; font-size: @fs_title; font-weight: 700; border: none;"));
  title_row->addWidget(region_title_lbl_, 1);

  prev_building_btn_ = new QPushButton(QStringLiteral("<"), sidebar);
  prev_building_btn_->setObjectName(QStringLiteral("AtlasPrevBuildingButton"));
  prev_building_btn_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  prev_building_btn_->setCursor(Qt::PointingHandCursor);
  prev_building_btn_->setToolTip(QStringLiteral("Previous building ([)"));
  atlas::set_style(prev_building_btn_, nav_icon_btn_style());
  connect(prev_building_btn_, &QPushButton::clicked, this, [this]() { step_building(-1); });
  title_row->addWidget(prev_building_btn_, 0, Qt::AlignTop);

  next_building_btn_ = new QPushButton(QStringLiteral(">"), sidebar);
  next_building_btn_->setObjectName(QStringLiteral("AtlasNextBuildingButton"));
  next_building_btn_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Fixed);
  next_building_btn_->setCursor(Qt::PointingHandCursor);
  next_building_btn_->setToolTip(QStringLiteral("Next building (])"));
  atlas::set_style(next_building_btn_, nav_icon_btn_style());
  connect(next_building_btn_, &QPushButton::clicked, this, [this]() { step_building(+1); });
  title_row->addWidget(next_building_btn_, 0, Qt::AlignTop);

  side_lay->addLayout(title_row);

  auto* chips_row = new QHBoxLayout();
  ui::theme_gaps(sidebar, chips_row, "space_sm");
  placement_chip_ = new QLabel(sidebar);
  placement_chip_->hide();
  coord_chip_ = new QLabel(sidebar);
  coord_chip_->hide();
  chips_row->addWidget(placement_chip_);
  chips_row->addWidget(coord_chip_);
  chips_row->addStretch(1);
  side_lay->addLayout(chips_row);

  preview_folders_ = new QComboBox(sidebar);
  preview_folders_->setObjectName(QStringLiteral("AtlasPreviewFolders"));
  preview_folders_->setPlaceholderText(QStringLiteral("Browse staged collections…"));
  preview_folders_->setAccessibleName(QStringLiteral("Staged model collections"));
  preview_folders_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
  preview_folders_->setMaxVisibleItems(12);
  connect(preview_folders_, &QComboBox::activated, this, [this](int index) {
    const auto id = preview_folders_->itemData(index).toString();
    if (!id.isEmpty()) load_region(id);
  });
  side_lay->addWidget(preview_folders_);
  refresh_preview_folders();

  filter_edit_ = new QLineEdit(sidebar);
  filter_edit_->setObjectName(QStringLiteral("AtlasBuildingFilterEdit"));
  filter_edit_->setPlaceholderText(QStringLiteral("Filter buildings..."));
  filter_edit_->setClearButtonEnabled(true);
  atlas::set_style(filter_edit_, QStringLiteral(
      "QLineEdit { background: @surface_alt; color: @text; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: @space_xs @space_md; font-size: @fs_caption; }"
      "QLineEdit:focus { border-color: @accent; background: @surface; }"));
  connect(filter_edit_, &QLineEdit::textChanged, this, [this](const QString&) {
    rebuild_building_cards();
    sync_controls();
  });
  side_lay->addWidget(filter_edit_);

  auto* scroll = new QScrollArea(sidebar);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  atlas::set_style(scroll, QStringLiteral("QScrollArea { background: transparent; border: none; }"));
  auto* cards_host = new QWidget(scroll);
  atlas::set_style(cards_host, QStringLiteral("background: transparent;"));
  cards_layout_ = new QVBoxLayout(cards_host);
  ui::theme_gaps(cards_host, cards_layout_, "space_md", {"0", "space_xs"});
  cards_layout_->addStretch(1);
  scroll->setWidget(cards_host);
  side_lay->addWidget(scroll, 1);

  auto* note_lbl = new QLabel(
      QStringLiteral("Local glTF/GLB files only. Atlas never starts Blender or ComfyUI."),
      sidebar);
  note_lbl->setWordWrap(true);
  atlas::set_style(note_lbl, QStringLiteral("color: @muted; font-size: @fs_micro; border: none;"));
  side_lay->addWidget(note_lbl);

  outer->addWidget(sidebar);

  // --- Right 3D Viewport Column ---
  auto* right_col = new QVBoxLayout();
  right_col->setContentsMargins(0, 0, 0, 0);
  right_col->setSpacing(0);

  // Header Strip
  auto* hdr = new QWidget(this);
  hdr->setObjectName(QStringLiteral("AtlasBuildingHeader"));
  atlas::set_style(hdr, QStringLiteral(
      "QWidget#AtlasBuildingHeader { background: @surface; border-bottom: 1px solid @border; }"));
  auto* hdr_lay = new QHBoxLayout(hdr);
  ui::theme_gaps(hdr, hdr_lay, "space_md", {"space_xl", "space_md"});

  viewer_title_lbl_ = new QLabel(QStringLiteral("Building 3D Viewer"), hdr);
  atlas::set_style(viewer_title_lbl_, QStringLiteral("color: @text; font-size: @fs_body; font-weight: 700; border: none;"));
  hdr_lay->addWidget(viewer_title_lbl_, 1);

  building_placement_chip_ = new QLabel(hdr);
  building_placement_chip_->hide();
  hdr_lay->addWidget(building_placement_chip_);

  building_coord_chip_ = new QLabel(hdr);
  building_coord_chip_->hide();
  hdr_lay->addWidget(building_coord_chip_);

  provenance_badge_ = new QLabel(QStringLiteral("nc_internal_only (not for game/)"), hdr);
  atlas::set_style(provenance_badge_, provenance_warning_style());
  hdr_lay->addWidget(provenance_badge_);

  renderer_badge_ = new QLabel(QStringLiteral("Qt Quick 3D · glTF"), hdr);
  atlas::set_style(renderer_badge_, QStringLiteral(
      "background: @info_bg; color: @info; border: 1px solid @info; "
      "border-radius: @radius_md; padding: @space_xxs @space_md; font-size: @fs_micro;"));
  hdr_lay->addWidget(renderer_badge_);

  right_col->addWidget(hdr);

  // Viewport Controls Strip
  auto* ctrl_bar = new QWidget(this);
  ctrl_bar->setObjectName(QStringLiteral("AtlasBuildingControls"));
  atlas::set_style(ctrl_bar, QStringLiteral(
      "QWidget#AtlasBuildingControls { background: @surface; border-bottom: 1px solid @border; }")
      + pill_btn_style(false));
  auto* ctrl_lay = new QHBoxLayout(ctrl_bar);
  ui::theme_gaps(ctrl_bar, ctrl_lay, "space_sm", {"space_xl", "space_sm"});

  dusk_btn_ = new QPushButton(QStringLiteral("Dusk"), ctrl_bar);
  dusk_btn_->setCheckable(true);
  dusk_btn_->setToolTip(QStringLiteral("Low warm key, cool rim, cool sky fill (4)"));
  connect(dusk_btn_, &QPushButton::clicked, this,
          [this]() { set_lighting_preset(LightingPreset::Dusk); });
  ctrl_lay->addWidget(dusk_btn_);

  moonlit_btn_ = new QPushButton(QStringLiteral("Moonlit"), ctrl_bar);
  moonlit_btn_->setCheckable(true);
  connect(moonlit_btn_, &QPushButton::clicked, this,
          [this]() { set_lighting_preset(LightingPreset::Moonlit); });
  ctrl_lay->addWidget(moonlit_btn_);

  warm_btn_ = new QPushButton(QStringLiteral("Warm Salon"), ctrl_bar);
  warm_btn_->setCheckable(true);
  connect(warm_btn_, &QPushButton::clicked, this,
          [this]() { set_lighting_preset(LightingPreset::WarmSalon); });
  ctrl_lay->addWidget(warm_btn_);

  clay_btn_ = new QPushButton(QStringLiteral("Clay"), ctrl_bar);
  clay_btn_->setCheckable(true);
  connect(clay_btn_, &QPushButton::clicked, this,
          [this]() { set_lighting_preset(LightingPreset::Clay); });
  ctrl_lay->addWidget(clay_btn_);

  wire_btn_ = new QPushButton(QStringLiteral("Wireframe (W)"), ctrl_bar);
  wire_btn_->setCheckable(true);
  connect(wire_btn_, &QPushButton::toggled, this, [this](bool on) {
    if (!syncing_ui_) set_wireframe_enabled(on);
  });
  ctrl_lay->addWidget(wire_btn_);

  ctrl_lay->addStretch(1);

  reload_btn_ = new QPushButton(QStringLiteral("Reload (F5)"), ctrl_bar);
  reload_btn_->setObjectName(QStringLiteral("AtlasReloadBuildingsButton"));
  reload_btn_->setToolTip(
      QStringLiteral("Re-scan this region's GLBs on disk and reload the active model (F5)"));
  connect(reload_btn_, &QPushButton::clicked, this, [this]() { reload_current_region(); });
  ctrl_lay->addWidget(reload_btn_);

  rotate_btn_ = new QPushButton(QStringLiteral("Turntable (T)"), ctrl_bar);
  rotate_btn_->setCheckable(true);
  connect(rotate_btn_, &QPushButton::toggled, this, [this](bool on) {
    if (!syncing_ui_) set_auto_rotate(on);
  });
  ctrl_lay->addWidget(rotate_btn_);

  motion_btn_ = new QPushButton(QStringLiteral("Motion: On"), ctrl_bar);
  motion_btn_->setCheckable(true);
  connect(motion_btn_, &QPushButton::toggled, this, [this](bool off) {
    if (!syncing_ui_) set_reduced_motion(off);
  });
  ctrl_lay->addWidget(motion_btn_);

  info_btn_ = new QPushButton(QStringLiteral("Info (I)"), ctrl_bar);
  info_btn_->setObjectName(QStringLiteral("AtlasInfoPanelToggleButton"));
  info_btn_->setCheckable(true);
  info_btn_->setToolTip(QStringLiteral("Show or collapse the model info panel (I)"));
  connect(info_btn_, &QPushButton::toggled, this, [this](bool visible) {
    if (!syncing_ui_) set_info_panel_visible(visible);
  });
  ctrl_lay->addWidget(info_btn_);

  right_col->addWidget(ctrl_bar);

  // Slim Camera Presets Strip (Iso + 5 orthographic elevations + Reset View)
  auto* cam_bar = new QWidget(this);
  cam_bar->setObjectName(QStringLiteral("AtlasCameraPresetsBar"));
  atlas::set_style(cam_bar, QStringLiteral(
      "QWidget#AtlasCameraPresetsBar { background: @bg; border-bottom: 1px solid @border; }")
      + pill_btn_style(true));
  auto* cam_lay = new QHBoxLayout(cam_bar);
  ui::theme_gaps(cam_bar, cam_lay, "space_xs", {"space_xl", "space_xs"});

  auto* cam_kicker = new QLabel(QStringLiteral("VIEW"), cam_bar);
  atlas::set_style(cam_kicker, QStringLiteral(
      "color: @muted; font-size: @fs_micro; font-weight: 700; letter-spacing: 0.6px; border: none;"));
  cam_lay->addWidget(cam_kicker);

  auto add_cam_btn = [&](const QString& label, const QString& tip, CameraViewPreset preset) {
    auto* btn = new QPushButton(label, cam_bar);
    btn->setCheckable(true);
    btn->setToolTip(tip);
    connect(btn, &QPushButton::clicked, this,
            [this, preset]() { set_camera_view_preset(preset); });
    cam_lay->addWidget(btn);
    return btn;
  };
  cam_iso_btn_ = add_cam_btn(QStringLiteral("Iso (0)"),
                             QStringLiteral("3/4 isometric inspection view (0)"),
                             CameraViewPreset::Iso);
  cam_front_btn_ = add_cam_btn(QStringLiteral("Front (5)"),
                               QStringLiteral("Front elevation view (5)"),
                               CameraViewPreset::Front);
  cam_right_btn_ = add_cam_btn(QStringLiteral("Right (6)"),
                               QStringLiteral("Right elevation view (6)"),
                               CameraViewPreset::Right);
  cam_back_btn_ = add_cam_btn(QStringLiteral("Back (7)"),
                              QStringLiteral("Back elevation view (7)"),
                              CameraViewPreset::Back);
  cam_left_btn_ = add_cam_btn(QStringLiteral("Left (8)"),
                              QStringLiteral("Left elevation view (8)"),
                              CameraViewPreset::Left);
  cam_top_btn_ = add_cam_btn(QStringLiteral("Top (9)"),
                             QStringLiteral("Top plan view (9)"),
                             CameraViewPreset::Top);

  reset_btn_ = new QPushButton(QStringLiteral("Reset View (R)"), cam_bar);
  connect(reset_btn_, &QPushButton::clicked, this, [this]() { reset_camera(); });
  cam_lay->addWidget(reset_btn_);

  cam_lay->addStretch(1);
  right_col->addWidget(cam_bar);

  // Central Qt Quick 3D Viewport
  quick_widget_ = new QQuickWidget(this);
  quick_widget_->setResizeMode(QQuickWidget::SizeRootObjectToView);
  const auto set_clear_color = [view = quick_widget_] {
    view->setClearColor(ui::theme_color(view, QStringLiteral("bg")));
  };
  set_clear_color();
  ui::follow_theme(quick_widget_, QStringLiteral("atlasViewportClear"), set_clear_color);
  quick_widget_->rootContext()->setContextProperty(QStringLiteral("buildingController"),
                                                   controller_);
  quick_widget_->setSource(
      QUrl(QStringLiteral("qrc:/atlas_buildings/qml/AtlasBuildingViewer3D.qml")));
  if (quick_widget_->status() == QQuickWidget::Error) {
    renderer_badge_->setText(QStringLiteral("Qt Quick 3D · Fallback"));
  }

  auto* view_row = new QHBoxLayout();
  view_row->setContentsMargins(0, 0, 0, 0);
  view_row->setSpacing(0);
  view_row->addWidget(quick_widget_, 1);

  // Info panel: what the model is, how big, where it came from, and its stats.json.
  info_panel_ = new QFrame(this);
  info_panel_->setObjectName(QStringLiteral("AtlasBuildingInfoPanel"));
  info_panel_->setFixedWidth(250);
  atlas::set_style(info_panel_, QStringLiteral(
      "QFrame#AtlasBuildingInfoPanel { background: @bg_sidebar; border-left: 1px solid @border; }"
      "QLabel { border: none; background: transparent; }"));
  auto* info_lay = new QVBoxLayout(info_panel_);
  ui::theme_gaps(info_panel_, info_lay, "space_xs", {"space_xl", "space_lg"});
  auto section = [&](const QString& text) {
    auto* k = new QLabel(text, info_panel_);
    atlas::set_style(k, QStringLiteral(
        "color: @accent; font-size: @fs_micro; font-weight: 700; letter-spacing: 0.6px; "
        "padding-top: @space_sm;"));
    info_lay->addWidget(k);
  };
  auto value = [&]() {
    auto* v = new QLabel(info_panel_);
    v->setWordWrap(true);
    v->setTextInteractionFlags(Qt::TextSelectableByMouse);
    atlas::set_style(v, QStringLiteral("color: @text; font-size: @fs_caption;"));
    info_lay->addWidget(v);
    return v;
  };
  section(QStringLiteral("PROVENANCE"));
  info_prov_pill_ = new QLabel(info_panel_);
  info_prov_pill_->setWordWrap(true);
  info_lay->addWidget(info_prov_pill_);
  section(QStringLiteral("TRIANGLES"));
  info_tris_lbl_ = value();
  section(QStringLiteral("LOD LEVELS"));
  info_lods_lbl_ = value();
  section(QStringLiteral("FOOTPRINT · HEIGHT"));
  info_size_lbl_ = value();
  section(QStringLiteral("STATS.JSON"));
  // Staged stats files carry 30+ rows: scroll them instead of growing the window.
  auto* stats_scroll = new QScrollArea(info_panel_);
  stats_scroll->setWidgetResizable(true);
  stats_scroll->setFrameShape(QFrame::NoFrame);
  stats_scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  atlas::set_style(stats_scroll, QStringLiteral("QScrollArea { background: transparent; border: none; }"));
  info_stats_lbl_ = new QLabel(stats_scroll);
  info_stats_lbl_->setWordWrap(true);
  info_stats_lbl_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
  info_stats_lbl_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  atlas::set_style(info_stats_lbl_, QStringLiteral("color: @text; font-size: @fs_micro;"));
  info_stats_lbl_->setTextFormat(Qt::RichText);
  stats_scroll->setWidget(info_stats_lbl_);
  info_lay->addWidget(stats_scroll, 1);
  view_row->addWidget(info_panel_);
  right_col->addLayout(view_row, 1);

  // Bottom Status / Source Strip
  auto* foot = new QWidget(this);
  foot->setObjectName(QStringLiteral("AtlasBuildingFooter"));
  atlas::set_style(foot, QStringLiteral(
      "QWidget#AtlasBuildingFooter { background: @surface; border-top: 1px solid @border; }"));
  auto* foot_lay = new QVBoxLayout(foot);
  ui::theme_gaps(foot, foot_lay, "space_xxs", {"space_xl", "space_sm"});

  auto* hint_lbl = new QLabel(
      QStringLiteral(
          "Drag: Orbit  ·  Wheel: Zoom  ·  Right/Shift-drag: Pan  ·  "
          "0/5-9: Iso/Front/Right/Back/Left/Top  ·  R: Reset  ·  T: Turntable  ·  "
          "W: Wireframe  ·  1-4: Lighting  ·  [/]: Prev/Next  ·  F5: Reload  ·  "
          "I: Info  ·  Esc: Close"),
      foot);
  hint_lbl->setWordWrap(true);
  atlas::set_style(hint_lbl, QStringLiteral("color: @text_secondary; font-size: @fs_micro; border: none;"));
  foot_lay->addWidget(hint_lbl);

  source_file_lbl_ = new QLabel(
      QStringLiteral("Source file: (none)  ·  Lazy GPU (Atlas opens fine without viewer)"), foot);
  atlas::set_style(source_file_lbl_,
      QStringLiteral("color: @muted; font-size: @fs_micro; border: none;"));
  foot_lay->addWidget(source_file_lbl_);

  right_col->addWidget(foot);
  outer->addLayout(right_col, 1);
}

}  // namespace rp::dashboard::atlas_buildings
