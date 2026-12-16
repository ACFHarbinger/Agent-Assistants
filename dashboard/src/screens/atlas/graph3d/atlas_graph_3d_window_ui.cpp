// AtlasGraph3DWindow widget layout and keyboard shortcuts.
#include "screens/atlas/graph3d/atlas_graph_3d_window.hpp"

#include <QCloseEvent>
#include <QColor>
#include <QFileInfo>
#include <QFont>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QImageReader>
#include <QKeySequence>
#include <QLabel>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPushButton>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickWidget>
#include <QRadialGradient>
#include <QShortcut>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <utility>

#include "net/api_client.hpp"

#include "screens/atlas/graph3d/atlas_graph_3d_window_detail.hpp"

namespace rp::dashboard::atlas_graph_3d {

namespace {

using namespace detail_graph_3d_window;

}  // namespace

void AtlasGraph3DWindow::build_ui() {
  setStyleSheet(QStringLiteral(
      "QWidget#AtlasGraph3DWindow { background: #140f0c; color: #f0e2d0; }"));
  setObjectName(QStringLiteral("AtlasGraph3DWindow"));

  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  // --- Compact Top Control Strip ---
  auto* top_bar = new QWidget(this);
  top_bar->setStyleSheet(QStringLiteral(
      "background: #1b1410; border-bottom: 1px solid #3c2b20;"));
  auto* top_lay = new QHBoxLayout(top_bar);
  top_lay->setContentsMargins(12, 7, 12, 7);
  top_lay->setSpacing(8);

  auto* title_lbl = new QLabel(QStringLiteral("3D Graph (§7)"), top_bar);
  QFont tf = title_lbl->font();
  tf.setBold(true);
  tf.setPointSize(11);
  title_lbl->setFont(tf);
  title_lbl->setStyleSheet(QStringLiteral("color: #f6d37b; border: none;"));
  top_lay->addWidget(title_lbl);

  auto* sync_pill = new QLabel(QStringLiteral("⇄ Synced with Atlas"), top_bar);
  sync_pill->setStyleSheet(QStringLiteral(
      "background: #172e25; color: #8ae6c1; border: 1px solid #3e9b78; "
      "border-radius: 9px; padding: 2px 9px; font-size: 11px; font-weight: 600;"));
  top_lay->addWidget(sync_pill);

  top_lay->addSpacing(6);

  gdd_btn_ = new QPushButton(QStringLiteral("GDD: OFF"), top_bar);
  gdd_btn_->setCheckable(true);
  gdd_btn_->setToolTip(
      QStringLiteral("Show GDD / Mechanics clauses on §7 edges (G). Off by default."));
  connect(gdd_btn_, &QPushButton::toggled, this, [this](bool on) {
    if (syncing_ui_) return;
    show_mechanics_ = on;
    controller_->set_filters(query_, undecided_only_, show_mechanics_);
    sync_header_buttons();
    emit show_mechanics_toggled(on);
  });
  top_lay->addWidget(gdd_btn_);

  safe_btn_ = new QPushButton(QStringLiteral("Safe Share: Off"), top_bar);
  safe_btn_->setCheckable(true);
  safe_btn_->setToolTip(QStringLiteral(
      "Safe Share mode: requests ?safe=1 so the control server masks portraits above T0."));
  connect(safe_btn_, &QPushButton::toggled, this, [this](bool on) {
    if (syncing_ui_) return;
    set_safe_share(on);
    emit safe_share_toggled(on);
  });
  top_lay->addWidget(safe_btn_);

  undecided_btn_ = new QPushButton(QStringLiteral("Undecided (U)"), top_bar);
  undecided_btn_->setCheckable(true);
  undecided_btn_->setToolTip(
      QStringLiteral("Filter to inferred / open / dashed relationships (U)"));
  connect(undecided_btn_, &QPushButton::toggled, this, [this](bool on) {
    if (syncing_ui_) return;
    undecided_only_ = on;
    controller_->set_filters(query_, undecided_only_, show_mechanics_);
    sync_header_buttons();
    emit undecided_only_toggled(on);
  });
  top_lay->addWidget(undecided_btn_);

  top_lay->addStretch(1);

  orbit_btn_ = new QPushButton(QStringLiteral("Auto-Orbit"), top_bar);
  orbit_btn_->setCheckable(true);
  orbit_btn_->setToolTip(QStringLiteral("Gentle 6°/s orbit (disabled when Motion is Off)"));
  connect(orbit_btn_, &QPushButton::toggled, this, [this](bool on) {
    if (syncing_ui_) return;
    set_auto_orbit(on);
  });
  top_lay->addWidget(orbit_btn_);

  motion_btn_ = new QPushButton(QStringLiteral("Motion: On"), top_bar);
  motion_btn_->setCheckable(true);
  motion_btn_->setToolTip(
      QStringLiteral("Reduced motion: disables auto-orbit, pulse halo, and eases fly-to instantly"));
  connect(motion_btn_, &QPushButton::toggled, this, [this](bool off) {
    if (syncing_ui_) return;
    set_reduced_motion(off);
  });
  top_lay->addWidget(motion_btn_);

  focus_btn_ = new QPushButton(QStringLiteral("Focus (F)"), top_bar);
  focus_btn_->setStyleSheet(button_style(false));
  focus_btn_->setToolTip(QStringLiteral("Fly camera to selected node (F)"));
  connect(focus_btn_, &QPushButton::clicked, this, [this]() { focus_selected(); });
  top_lay->addWidget(focus_btn_);

  reset_btn_ = new QPushButton(QStringLiteral("Reset (R)"), top_bar);
  reset_btn_->setStyleSheet(button_style(false));
  reset_btn_->setToolTip(QStringLiteral("Reset 3D orbit camera to overview (R)"));
  connect(reset_btn_, &QPushButton::clicked, this, [this]() { reset_camera(); });
  top_lay->addWidget(reset_btn_);

  renderer_badge_ = new QLabel(QStringLiteral("Qt Quick 3D · GPU"), top_bar);
  renderer_badge_->setStyleSheet(QStringLiteral(
      "background: #231a29; color: #cfb5f5; border: 1px solid #593e7a; "
      "border-radius: 9px; padding: 2px 9px; font-size: 11px;"));
  top_lay->addWidget(renderer_badge_);

  root->addWidget(top_bar);

  // View strip: fit and three orbit presets. Keys stay clear of R, F, G, U, and Esc.
  auto* view_bar = new QWidget(this);
  view_bar->setObjectName(QStringLiteral("atlasGraph3DViewBar"));
  view_bar->setStyleSheet(QStringLiteral(
      "background: #140f0c; border-bottom: 1px solid #3c2b20;"));
  auto* view_lay = new QHBoxLayout(view_bar);
  view_lay->setContentsMargins(12, 5, 12, 5);
  view_lay->setSpacing(6);

  auto* view_kicker = new QLabel(QStringLiteral("VIEW"), view_bar);
  view_kicker->setStyleSheet(QStringLiteral(
      "color: #d9a74a; font-size: 10px; font-weight: 700; letter-spacing: 0.8px; border: none;"));
  view_lay->addWidget(view_kicker);

  auto add_view_btn = [&](const QString& label, const QString& tip) {
    auto* btn = new QPushButton(label, view_bar);
    btn->setCheckable(true);
    btn->setToolTip(tip);
    btn->setStyleSheet(button_style(false));
    view_lay->addWidget(btn);
    return btn;
  };
  fit_btn_ = add_view_btn(QStringLiteral("Fit (0)"),
                          QStringLiteral("Frame the whole relationship graph (0 or Home)"));
  connect(fit_btn_, &QPushButton::clicked, this, [this]() { fit_camera(); });
  front_btn_ = add_view_btn(QStringLiteral("Front (1)"),
                            QStringLiteral("Look along the rings from the front (1)"));
  connect(front_btn_, &QPushButton::clicked, this, [this]() {
    apply_camera_preset(CameraPreset::Front);
  });
  quarter_btn_ = add_view_btn(QStringLiteral("3/4 (2)"),
                              QStringLiteral("Three-quarter orbit, the easiest read of the rings (2)"));
  connect(quarter_btn_, &QPushButton::clicked, this, [this]() {
    apply_camera_preset(CameraPreset::ThreeQuarter);
  });
  top_btn_ = add_view_btn(QStringLiteral("Top (3)"),
                          QStringLiteral("Look down on the rings (3)"));
  connect(top_btn_, &QPushButton::clicked, this, [this]() {
    apply_camera_preset(CameraPreset::Top);
  });

  view_lay->addSpacing(8);
  labels_btn_ = new QPushButton(QStringLiteral("Labels: On"), view_bar);
  labels_btn_->setCheckable(true);
  labels_btn_->setChecked(true);
  labels_btn_->setToolTip(QStringLiteral(
      "Show or hide node names and 1-hop edge labels in the 3D view (L). "
      "The selected name stays in the bar below."));
  connect(labels_btn_, &QPushButton::toggled, this, [this](bool on) {
    if (syncing_ui_) return;
    set_labels_visible(on);
  });
  view_lay->addWidget(labels_btn_);
  view_lay->addStretch(1);
  root->addWidget(view_bar);

  // --- Central Qt Quick 3D Viewport ---
  quick_widget_ = new QQuickWidget(this);
  quick_widget_->setResizeMode(QQuickWidget::SizeRootObjectToView);
  quick_widget_->setClearColor(QColor("#120d0b"));

  portrait_provider_ = new AtlasPortraitImageProvider();
  quick_widget_->engine()->addImageProvider(QStringLiteral("atlas_portraits"), portrait_provider_);
  quick_widget_->rootContext()->setContextProperty(QStringLiteral("graph3dController"),
                                                   controller_);
  quick_widget_->setSource(QUrl(QStringLiteral("qrc:/atlas_graph_3d/qml/AtlasGraph3D.qml")));

  if (quick_widget_->status() == QQuickWidget::Error) {
    renderer_badge_->setText(QStringLiteral("Qt Quick 3D · Fallback"));
  }
  connect(quick_widget_, &QQuickWidget::statusChanged, this,
          [this](QQuickWidget::Status) { refresh_empty_state(); });

  auto* stage = new QWidget(this);
  auto* stage_grid = new QGridLayout(stage);
  stage_grid->setContentsMargins(0, 0, 0, 0);
  stage_grid->setSpacing(0);
  stage_grid->addWidget(quick_widget_, 0, 0);

  empty_fallback_ = new QLabel(stage);
  empty_fallback_->setObjectName(QStringLiteral("atlasGraph3DEmptyState"));
  empty_fallback_->setWordWrap(true);
  empty_fallback_->setAlignment(Qt::AlignCenter);
  empty_fallback_->setMaximumWidth(460);
  empty_fallback_->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  empty_fallback_->setStyleSheet(QStringLiteral(
      "QLabel { color: #f6e7d4; background: rgba(20, 15, 12, 220); "
      "border: 1px solid #d9a74a; border-radius: 10px; padding: 16px 18px; font-size: 13px; }"));
  empty_fallback_->hide();
  stage_grid->addWidget(empty_fallback_, 0, 0, Qt::AlignCenter);
  root->addWidget(stage, 1);

  // --- Compact Bottom Selection & Sync Bar ---
  auto* bot_bar = new QWidget(this);
  bot_bar->setStyleSheet(QStringLiteral(
      "background: #1b1410; border-top: 1px solid #3c2b20;"));
  auto* bot_lay = new QHBoxLayout(bot_bar);
  bot_lay->setContentsMargins(12, 7, 12, 7);
  bot_lay->setSpacing(10);

  selection_badge_ = new QLabel(QStringLiteral("●"), bot_bar);
  selection_badge_->setStyleSheet(QStringLiteral("color: #d9a74a; font-size: 14px; border: none;"));
  bot_lay->addWidget(selection_badge_);

  selection_summary_ = new QLabel(
      QStringLiteral("No node selected — click any 3D medallion to inspect 1-hop relationships"),
      bot_bar);
  selection_summary_->setStyleSheet(QStringLiteral("color: #ead8c5; font-size: 12px; border: none;"));
  bot_lay->addWidget(selection_summary_, 1);

  auto* legend_lbl = new QLabel(
      QStringLiteral("<span style='color:#d9a74a'>●</span> Boss  "
                     "<span style='color:#3e9b78'>●</span> Squad 1  "
                     "<span style='color:#3aa6a6'>●</span> Squad 2  "
                     "<span style='color:#e38b3b'>●</span> Elite  "
                     "<span style='color:#a678e2'>●</span> Faction/Place  "
                     "<span style='color:#8c7565'>◌</span> Open (?)"),
      bot_bar);
  legend_lbl->setStyleSheet(QStringLiteral("color: #bfa992; font-size: 11px; border: none;"));
  bot_lay->addWidget(legend_lbl);

  jump_map_btn_ = new QPushButton(QStringLiteral("Jump on Map ⇄"), bot_bar);
  jump_map_btn_->setStyleSheet(button_style(true, "#26372d", "#48b68c", "#b8f7dc"));
  jump_map_btn_->setEnabled(false);
  jump_map_btn_->setToolTip(
      QStringLiteral("Switch the main Atlas window to Map and focus this character's region"));
  connect(jump_map_btn_, &QPushButton::clicked, this, [this]() {
    const QString sel = controller_->selected_id();
    if (!sel.isEmpty()) emit jump_on_map_requested(sel);
  });
  bot_lay->addWidget(jump_map_btn_);

  root->addWidget(bot_bar);
}

void AtlasGraph3DWindow::setup_shortcuts() {
  auto bind = [this](const QKeySequence& seq, auto fn) {
    auto* sc = new QShortcut(seq, this);
    sc->setContext(Qt::WindowShortcut);
    connect(sc, &QShortcut::activated, this, fn);
  };
  bind(QKeySequence(Qt::Key_R), [this]() { reset_camera(); });
  bind(QKeySequence(Qt::Key_F), [this]() { focus_selected(); });
  bind(QKeySequence(Qt::Key_Escape), [this]() {
    set_selected_id({});
    emit entity_selected({});
  });
  bind(QKeySequence(Qt::Key_G), [this]() { gdd_btn_->toggle(); });
  bind(QKeySequence(Qt::Key_U), [this]() { undecided_btn_->toggle(); });
  bind(QKeySequence(Qt::Key_0), [this]() { fit_camera(); });
  bind(QKeySequence(Qt::Key_Home), [this]() { fit_camera(); });
  bind(QKeySequence(Qt::Key_1), [this]() { apply_camera_preset(CameraPreset::Front); });
  bind(QKeySequence(Qt::Key_2), [this]() { apply_camera_preset(CameraPreset::ThreeQuarter); });
  bind(QKeySequence(Qt::Key_3), [this]() { apply_camera_preset(CameraPreset::Top); });
  bind(QKeySequence(Qt::Key_L), [this]() {
    if (labels_btn_) labels_btn_->toggle();
  });
}

}  // namespace rp::dashboard::atlas_graph_3d
