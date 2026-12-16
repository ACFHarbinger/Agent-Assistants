// AtlasBuildingViewerWindow construction and widget layout.
#include "screens/atlas/buildings/atlas_building_viewer.hpp"

#include <QCloseEvent>
#include <QColor>
#include <QFont>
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

static void init_atlas_buildings_resources() { Q_INIT_RESOURCE(atlas_buildings); }

namespace rp::dashboard::atlas_buildings {

namespace {

using namespace detail_building_viewer;

QString nav_icon_btn_style() {
  return QStringLiteral(
      "QPushButton { background: #211813; color: #e2d1be; border: 1px solid #4a3527; "
      "border-radius: 5px; padding: 0px; font-size: 12px; font-weight: 700; }"
      "QPushButton:hover { background: #2e221b; border-color: #d9a74a; color: #fbe2a1; }"
      "QPushButton:disabled { color: #5d4d40; border-color: #2e2119; background: #1a130f; }");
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
  resize(1180, 740);
  setMinimumSize(760, 500);

  controller_ = new BuildingViewerController(this);
  connect(controller_, &BuildingViewerController::shading_changed, this,
          [this]() { sync_controls(); });
  connect(controller_, &BuildingViewerController::motion_changed, this,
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

void AtlasBuildingViewerWindow::build_ui() {
  setObjectName(QStringLiteral("AtlasBuildingViewerWindow"));
  setStyleSheet(QStringLiteral(
      "QWidget#AtlasBuildingViewerWindow { background: #140f0c; color: #f0e2d0; }"));

  auto* outer = new QHBoxLayout(this);
  outer->setContentsMargins(0, 0, 0, 0);
  outer->setSpacing(0);

  // --- Left Region Buildings Sidebar (matches U0 mockup 05) ---
  auto* sidebar = new QFrame(this);
  sidebar->setFixedWidth(285);
  sidebar->setStyleSheet(QStringLiteral(
      "QFrame { background: #18120e; border-right: 1px solid #3c2b20; }"));
  auto* side_lay = new QVBoxLayout(sidebar);
  side_lay->setContentsMargins(14, 12, 14, 12);
  side_lay->setSpacing(8);

  auto* kicker = new QLabel(QStringLiteral("REGION BUILDINGS (U6 · LOCAL glTF)"), sidebar);
  kicker->setStyleSheet(QStringLiteral(
      "color: #d9a74a; font-size: 10px; font-weight: 700; letter-spacing: 0.6px; border: none;"));
  side_lay->addWidget(kicker);

  auto* title_row = new QHBoxLayout();
  title_row->setContentsMargins(0, 0, 0, 0);
  title_row->setSpacing(4);

  region_title_lbl_ = new QLabel(QStringLiteral("Select a Region"), sidebar);
  QFont rtf = region_title_lbl_->font();
  rtf.setPointSize(13);
  rtf.setBold(true);
  region_title_lbl_->setFont(rtf);
  region_title_lbl_->setWordWrap(true);
  region_title_lbl_->setStyleSheet(QStringLiteral("color: #f7ead7; border: none;"));
  title_row->addWidget(region_title_lbl_, 1);

  prev_building_btn_ = new QPushButton(QStringLiteral("<"), sidebar);
  prev_building_btn_->setObjectName(QStringLiteral("AtlasPrevBuildingButton"));
  prev_building_btn_->setFixedSize(24, 22);
  prev_building_btn_->setCursor(Qt::PointingHandCursor);
  prev_building_btn_->setToolTip(QStringLiteral("Previous building ([)"));
  prev_building_btn_->setStyleSheet(nav_icon_btn_style());
  connect(prev_building_btn_, &QPushButton::clicked, this, [this]() { step_building(-1); });
  title_row->addWidget(prev_building_btn_, 0, Qt::AlignTop);

  next_building_btn_ = new QPushButton(QStringLiteral(">"), sidebar);
  next_building_btn_->setObjectName(QStringLiteral("AtlasNextBuildingButton"));
  next_building_btn_->setFixedSize(24, 22);
  next_building_btn_->setCursor(Qt::PointingHandCursor);
  next_building_btn_->setToolTip(QStringLiteral("Next building (])"));
  next_building_btn_->setStyleSheet(nav_icon_btn_style());
  connect(next_building_btn_, &QPushButton::clicked, this, [this]() { step_building(+1); });
  title_row->addWidget(next_building_btn_, 0, Qt::AlignTop);

  side_lay->addLayout(title_row);

  auto* chips_row = new QHBoxLayout();
  chips_row->setSpacing(6);
  placement_chip_ = new QLabel(sidebar);
  placement_chip_->hide();
  coord_chip_ = new QLabel(sidebar);
  coord_chip_->hide();
  chips_row->addWidget(placement_chip_);
  chips_row->addWidget(coord_chip_);
  chips_row->addStretch(1);
  side_lay->addLayout(chips_row);

  filter_edit_ = new QLineEdit(sidebar);
  filter_edit_->setObjectName(QStringLiteral("AtlasBuildingFilterEdit"));
  filter_edit_->setPlaceholderText(QStringLiteral("Filter buildings..."));
  filter_edit_->setClearButtonEnabled(true);
  filter_edit_->setStyleSheet(QStringLiteral(
      "QLineEdit { background: #211813; color: #f0e2d0; border: 1px solid #4a3527; "
      "border-radius: 7px; padding: 5px 8px; font-size: 11px; }"
      "QLineEdit:focus { border-color: #d9a74a; background: #261c16; }"));
  connect(filter_edit_, &QLineEdit::textChanged, this, [this](const QString&) {
    rebuild_building_cards();
    sync_controls();
  });
  side_lay->addWidget(filter_edit_);

  auto* scroll = new QScrollArea(sidebar);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
  scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));
  auto* cards_host = new QWidget(scroll);
  cards_host->setStyleSheet(QStringLiteral("background: transparent;"));
  cards_layout_ = new QVBoxLayout(cards_host);
  cards_layout_->setContentsMargins(0, 4, 0, 4);
  cards_layout_->setSpacing(8);
  cards_layout_->addStretch(1);
  scroll->setWidget(cards_host);
  side_lay->addWidget(scroll, 1);

  auto* note_lbl = new QLabel(
      QStringLiteral("Local glTF/GLB files only. Atlas never starts Blender or ComfyUI."),
      sidebar);
  note_lbl->setWordWrap(true);
  note_lbl->setStyleSheet(QStringLiteral("color: #9e8a78; font-size: 10px; border: none;"));
  side_lay->addWidget(note_lbl);

  outer->addWidget(sidebar);

  // --- Right 3D Viewport Column ---
  auto* right_col = new QVBoxLayout();
  right_col->setContentsMargins(0, 0, 0, 0);
  right_col->setSpacing(0);

  // Header Strip
  auto* hdr = new QWidget(this);
  hdr->setStyleSheet(QStringLiteral(
      "background: #1b1410; border-bottom: 1px solid #3c2b20;"));
  auto* hdr_lay = new QHBoxLayout(hdr);
  hdr_lay->setContentsMargins(14, 8, 14, 8);
  hdr_lay->setSpacing(8);

  viewer_title_lbl_ = new QLabel(QStringLiteral("Building 3D Viewer"), hdr);
  QFont vtf = viewer_title_lbl_->font();
  vtf.setPointSize(11);
  vtf.setBold(true);
  viewer_title_lbl_->setFont(vtf);
  viewer_title_lbl_->setStyleSheet(QStringLiteral("color: #f6d37b; border: none;"));
  hdr_lay->addWidget(viewer_title_lbl_, 1);

  building_placement_chip_ = new QLabel(hdr);
  building_placement_chip_->hide();
  hdr_lay->addWidget(building_placement_chip_);

  building_coord_chip_ = new QLabel(hdr);
  building_coord_chip_->hide();
  hdr_lay->addWidget(building_coord_chip_);

  provenance_badge_ = new QLabel(QStringLiteral("nc_internal_only (not for game/)"), hdr);
  provenance_badge_->setStyleSheet(QStringLiteral(
      "background: #362212; color: #f7ba74; border: 1px dashed #e38b3b; "
      "border-radius: 7px; padding: 2px 9px; font-size: 10px; font-weight: 600;"));
  hdr_lay->addWidget(provenance_badge_);

  renderer_badge_ = new QLabel(QStringLiteral("Qt Quick 3D · glTF"), hdr);
  renderer_badge_->setStyleSheet(QStringLiteral(
      "background: #231a29; color: #cfb5f5; border: 1px solid #593e7a; "
      "border-radius: 8px; padding: 2px 9px; font-size: 10px;"));
  hdr_lay->addWidget(renderer_badge_);

  right_col->addWidget(hdr);

  // Viewport Controls Strip
  auto* ctrl_bar = new QWidget(this);
  ctrl_bar->setStyleSheet(QStringLiteral(
      "background: #17110e; border-bottom: 1px solid #2e2119;"));
  auto* ctrl_lay = new QHBoxLayout(ctrl_bar);
  ctrl_lay->setContentsMargins(14, 6, 14, 6);
  ctrl_lay->setSpacing(6);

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

  ctrl_lay->addSpacing(8);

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
  reload_btn_->setStyleSheet(pill_btn_style(false));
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
  cam_bar->setStyleSheet(QStringLiteral(
      "background: #140f0c; border-bottom: 1px solid #2e2119;"));
  auto* cam_lay = new QHBoxLayout(cam_bar);
  cam_lay->setContentsMargins(14, 4, 14, 5);
  cam_lay->setSpacing(5);

  auto* cam_kicker = new QLabel(QStringLiteral("VIEW"), cam_bar);
  cam_kicker->setStyleSheet(QStringLiteral(
      "color: #9e8a78; font-size: 10px; font-weight: 700; letter-spacing: 0.6px; border: none;"));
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

  cam_lay->addSpacing(8);

  reset_btn_ = new QPushButton(QStringLiteral("Reset View (R)"), cam_bar);
  reset_btn_->setStyleSheet(compact_pill_btn_style(false));
  connect(reset_btn_, &QPushButton::clicked, this, [this]() { reset_camera(); });
  cam_lay->addWidget(reset_btn_);

  cam_lay->addStretch(1);
  right_col->addWidget(cam_bar);

  // Central Qt Quick 3D Viewport
  quick_widget_ = new QQuickWidget(this);
  quick_widget_->setResizeMode(QQuickWidget::SizeRootObjectToView);
  quick_widget_->setClearColor(QColor("#11131e"));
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
  info_panel_->setStyleSheet(QStringLiteral(
      "QFrame#AtlasBuildingInfoPanel { background: #17110e; border-left: 1px solid #3c2b20; }"
      "QLabel { border: none; background: transparent; }"));
  auto* info_lay = new QVBoxLayout(info_panel_);
  info_lay->setContentsMargins(12, 10, 12, 10);
  info_lay->setSpacing(4);
  auto section = [&](const QString& text) {
    auto* k = new QLabel(text, info_panel_);
    k->setStyleSheet(QStringLiteral(
        "color: #d9a74a; font-size: 10px; font-weight: 700; letter-spacing: 0.6px; "
        "padding-top: 6px;"));
    info_lay->addWidget(k);
  };
  auto value = [&]() {
    auto* v = new QLabel(info_panel_);
    v->setWordWrap(true);
    v->setTextInteractionFlags(Qt::TextSelectableByMouse);
    v->setStyleSheet(QStringLiteral("color: #f0e2d0; font-size: 11px;"));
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
  stats_scroll->setStyleSheet(QStringLiteral("QScrollArea { background: transparent; border: none; }"));
  info_stats_lbl_ = new QLabel(stats_scroll);
  info_stats_lbl_->setWordWrap(true);
  info_stats_lbl_->setAlignment(Qt::AlignTop | Qt::AlignLeft);
  info_stats_lbl_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  info_stats_lbl_->setStyleSheet(QStringLiteral("color: #f0e2d0; font-size: 10px;"));
  info_stats_lbl_->setTextFormat(Qt::RichText);
  stats_scroll->setWidget(info_stats_lbl_);
  info_lay->addWidget(stats_scroll, 1);
  view_row->addWidget(info_panel_);
  right_col->addLayout(view_row, 1);

  // Bottom Status / Source Strip
  auto* foot = new QWidget(this);
  foot->setStyleSheet(QStringLiteral(
      "background: #1b1410; border-top: 1px solid #3c2b20;"));
  auto* foot_lay = new QVBoxLayout(foot);
  foot_lay->setContentsMargins(14, 6, 14, 7);
  foot_lay->setSpacing(2);

  auto* hint_lbl = new QLabel(
      QStringLiteral(
          "Drag: Orbit  ·  Wheel: Zoom  ·  Right/Shift-drag: Pan  ·  "
          "0/5-9: Iso/Front/Right/Back/Left/Top  ·  R: Reset  ·  T: Turntable  ·  "
          "W: Wireframe  ·  1-4: Lighting  ·  [/]: Prev/Next  ·  F5: Reload  ·  "
          "I: Info  ·  Esc: Close"),
      foot);
  hint_lbl->setWordWrap(true);
  hint_lbl->setStyleSheet(QStringLiteral("color: #bfa992; font-size: 10px; border: none;"));
  foot_lay->addWidget(hint_lbl);

  source_file_lbl_ = new QLabel(
      QStringLiteral("Source file: (none)  ·  Lazy GPU (Atlas opens fine without viewer)"), foot);
  source_file_lbl_->setStyleSheet(
      QStringLiteral("color: #9e8a78; font-size: 10px; border: none;"));
  foot_lay->addWidget(source_file_lbl_);

  right_col->addWidget(foot);
  outer->addLayout(right_col, 1);
}

}  // namespace rp::dashboard::atlas_buildings
