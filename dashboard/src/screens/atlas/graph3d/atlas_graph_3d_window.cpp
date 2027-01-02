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
#include <QLineEdit>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPixmap>
#include <QPushButton>
#include <QQmlContext>
#include <QQmlEngine>
#include <QQmlError>
#include <QQuickWidget>
#include <QRadialGradient>
#include <QShortcut>
#include <QSignalBlocker>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QVariantMap>

#include <algorithm>
#include <cmath>
#include <utility>

#include "net/api_client.hpp"

#include "screens/atlas/graph3d/atlas_graph_3d_window_detail.hpp"

static void init_atlas_graph_3d_resources() { Q_INIT_RESOURCE(atlas_graph_3d); }

namespace rp::dashboard::atlas_graph_3d {

namespace {

using namespace detail_graph_3d_window;

}  // namespace

// ===========================================================================
// AtlasGraph3DWindow
// ===========================================================================
AtlasGraph3DWindow::AtlasGraph3DWindow(QWidget* parent)
    : QWidget(parent, Qt::Window) {
  init_atlas_graph_3d_resources();
  setWindowTitle(QStringLiteral("Rogue Play Atlas — 3D Relationship Graph (§7)"));
  resize(1160, 760);
  setMinimumSize(720, 480);

  controller_ = new Graph3DController(this);
  connect(controller_, &Graph3DController::node_selected_by_user, this,
          &AtlasGraph3DWindow::entity_selected);
  connect(controller_, &Graph3DController::selection_cleared_by_user, this,
          [this]() { emit entity_selected({}); });
  connect(controller_, &Graph3DController::scene_changed, this,
          [this]() { refresh_bottom_bar(); });
  connect(controller_, &Graph3DController::motion_changed, this, [this]() {
    auto_orbit_ = controller_->auto_orbit();
    reduced_motion_ = controller_->reduced_motion();
    sync_header_buttons();
  });
  connect(controller_, &Graph3DController::camera_nudged, this, [this]() {
    if (active_view_preset_ < 0) return;
    active_view_preset_ = -1;
    sync_view_buttons();
  });

  build_ui();
  setup_shortcuts();
  sync_header_buttons();
  refresh_bottom_bar();
  refresh_empty_state();
  ui::follow_theme(this, QStringLiteral("graph3dSelection"), [this] { refresh_bottom_bar(); });
}

AtlasGraph3DWindow::~AtlasGraph3DWindow() {
  // Unload the QML scene before Qt destroys child `controller_` so QML bindings never
  // evaluate against a null context property during teardown.
  if (quick_widget_) {
    quick_widget_->setSource(QUrl());
  }
}

void AtlasGraph3DWindow::set_api_client(rp::dashboard::ApiClient* api) {
  api_ = api;
  if (!controller_->layout().nodes.empty()) load_portraits();
}

void AtlasGraph3DWindow::set_repo_root(std::filesystem::path repo_root) {
  repo_root_ = std::move(repo_root);
  if (!api_ && !controller_->layout().nodes.empty()) load_portraits();
}

void AtlasGraph3DWindow::set_index(const rp::dashboard::atlas_shell::AtlasIndex& index) {
  index_set_ = true;
  if (portrait_provider_) portrait_provider_->clear_portraits();
  controller_->set_index(index);
  if (portrait_provider_) portrait_provider_->set_layout(controller_->layout());
  load_portraits();
  refresh_empty_state();
}

void AtlasGraph3DWindow::set_selected_id(const QString& id) {
  controller_->set_selected_id(id);
}

void AtlasGraph3DWindow::set_filters(const QString& query, bool undecided_only,
                                     bool show_mechanics) {
  query_ = query;
  if (search_edit_->text() != query) {
    const QSignalBlocker blocker(search_edit_);
    search_edit_->setText(query);
  }
  undecided_only_ = undecided_only;
  show_mechanics_ = show_mechanics;
  controller_->set_filters(query_, undecided_only_, show_mechanics_);
  sync_header_buttons();
}

void AtlasGraph3DWindow::set_safe_share(bool safe_share) {
  if (safe_share_ == safe_share) {
    sync_header_buttons();
    return;
  }
  safe_share_ = safe_share;
  if (portrait_provider_) portrait_provider_->clear_portraits();
  controller_->set_safe_share(safe_share_);
  load_portraits();
  sync_header_buttons();
}

void AtlasGraph3DWindow::set_reduced_motion(bool reduced) {
  reduced_motion_ = reduced;
  if (reduced_motion_) auto_orbit_ = false;
  controller_->set_reduced_motion(reduced_motion_);
  sync_header_buttons();
}

void AtlasGraph3DWindow::set_auto_orbit(bool enabled) {
  auto_orbit_ = enabled && !reduced_motion_;
  controller_->set_auto_orbit(auto_orbit_);
  sync_header_buttons();
}

void AtlasGraph3DWindow::reset_camera() {
  active_view_preset_ = -1;
  controller_->resetCamera();
  sync_view_buttons();
}

void AtlasGraph3DWindow::focus_selected() {
  active_view_preset_ = -1;
  controller_->focusSelected();
  sync_view_buttons();
}

void AtlasGraph3DWindow::fit_camera() { apply_camera_preset(CameraPreset::Fit); }

void AtlasGraph3DWindow::apply_camera_preset(CameraPreset preset) {
  active_view_preset_ = static_cast<int>(preset);
  double aspect = 16.0 / 9.0;
  if (quick_widget_ && quick_widget_->height() >= 8) {
    aspect = static_cast<double>(quick_widget_->width()) /
             static_cast<double>(quick_widget_->height());
  }
  controller_->applyCameraPreset(static_cast<int>(preset), aspect);
  sync_view_buttons();
}

bool AtlasGraph3DWindow::labels_visible() const {
  return controller_ && controller_->labels_visible();
}

void AtlasGraph3DWindow::set_labels_visible(bool visible) {
  if (!controller_) return;
  controller_->set_labels_visible(visible);
  sync_view_buttons();
}

QString AtlasGraph3DWindow::empty_state_text() const {
  return controller_ ? controller_->empty_message() : QString();
}

bool AtlasGraph3DWindow::quick_ready() const {
  return quick_widget_ && quick_widget_->status() == QQuickWidget::Ready;
}

QString AtlasGraph3DWindow::selection_summary_text() const {
  return selection_summary_ ? selection_summary_->text() : QString();
}

void AtlasGraph3DWindow::sync_header_buttons() {
  syncing_ui_ = true;
  if (gdd_btn_) {
    gdd_btn_->setChecked(show_mechanics_);
    gdd_btn_->setText(show_mechanics_ ? QStringLiteral("GDD: ON") : QStringLiteral("GDD: OFF"));
    atlas::set_style(gdd_btn_, button_style(show_mechanics_));
  }
  if (safe_btn_) {
    safe_btn_->setChecked(safe_share_);
    safe_btn_->setText(safe_share_ ? QStringLiteral("Safe Share: T0")
                                   : QStringLiteral("Safe Share: Off"));
    atlas::set_style(safe_btn_, button_style(safe_share_));
  }
  if (undecided_btn_) {
    undecided_btn_->setChecked(undecided_only_);
    atlas::set_style(undecided_btn_, button_style(undecided_only_));
  }
  if (orbit_btn_) {
    orbit_btn_->setEnabled(!reduced_motion_);
    orbit_btn_->setChecked(auto_orbit_ && !reduced_motion_);
    atlas::set_style(orbit_btn_, button_style(auto_orbit_ && !reduced_motion_));
  }
  if (motion_btn_) {
    motion_btn_->setChecked(reduced_motion_);
    motion_btn_->setText(reduced_motion_ ? QStringLiteral("Motion: Off")
                                         : QStringLiteral("Motion: On"));
    atlas::set_style(motion_btn_, button_style(reduced_motion_));
  }
  syncing_ui_ = false;
  sync_view_buttons();
}

void AtlasGraph3DWindow::sync_view_buttons() {
  const auto mark = [this](QPushButton* btn, CameraPreset preset) {
    if (!btn) return;
    const bool on = active_view_preset_ == static_cast<int>(preset);
    btn->setChecked(on);
    atlas::set_style(btn, button_style(on));
  };
  mark(fit_btn_, CameraPreset::Fit);
  mark(front_btn_, CameraPreset::Front);
  mark(quarter_btn_, CameraPreset::ThreeQuarter);
  mark(top_btn_, CameraPreset::Top);
  if (labels_btn_ && controller_) {
    const bool on = controller_->labels_visible();
    syncing_ui_ = true;
    labels_btn_->setChecked(on);
    labels_btn_->setText(on ? QStringLiteral("Labels: On") : QStringLiteral("Labels: Off"));
    atlas::set_style(labels_btn_, button_style(on));
    syncing_ui_ = false;
  }
}

void AtlasGraph3DWindow::refresh_empty_state() {
  if (!controller_) return;
  QString msg;
  const bool quick_err = quick_widget_ && quick_widget_->status() == QQuickWidget::Error;
  const bool quick_ok = quick_widget_ && quick_widget_->status() == QQuickWidget::Ready;
  if (quick_err) {
    msg = QStringLiteral(
        "Qt Quick 3D did not load, so the 3D scene is missing. "
        "Fit, Front, 3/4, and Top still move the camera from this window.");
  } else if (!index_set_) {
    msg = QStringLiteral(
        "Waiting for a lore index. This view needs /lore/index graph nodes and edges "
        "before it can draw the relationship map.");
  } else if (controller_->layout().nodes.empty()) {
    msg = QStringLiteral(
        "This lore index has no §7 relationship graph. Nodes and edges are missing, "
        "so there is nothing to orbit.");
  }
  controller_->set_empty_message(msg);
  if (!empty_fallback_) return;
  if (!quick_ok && !msg.isEmpty()) {
    empty_fallback_->setText(msg);
    empty_fallback_->show();
    empty_fallback_->raise();
  } else {
    empty_fallback_->hide();
  }
}

void AtlasGraph3DWindow::refresh_bottom_bar() {
  if (!selection_summary_) return;
  const QString sel = controller_->selected_id();
  const auto& layout = controller_->layout();
  const auto& vs = controller_->view_state();
  const int idx = find_node_3d_index(layout, sel.toStdString());
  if (idx < 0) selection_badge_->setText(QStringLiteral("●"));
  if (layout.nodes.empty()) {
    selection_summary_->setText(
        index_set_ ? QStringLiteral("Index loaded, but §7 nodes and edges are missing")
                   : QStringLiteral("Waiting for /lore/index — graph nodes and edges are missing"));
    jump_map_btn_->setEnabled(false);
    return;
  }
  if (idx < 0) {
    selection_summary_->setText(QStringLiteral(
        "Showing %1 nodes · %2 edges — click any 3D medallion to isolate its 1-hop neighborhood")
                                    .arg(vs.visible_nodes.size())
                                    .arg(vs.visible_edges.size()));
    jump_map_btn_->setEnabled(false);
    return;
  }

  const auto& n = layout.nodes[static_cast<std::size_t>(idx)];
  const qreal scale = selection_badge_->devicePixelRatioF();
  auto badge = QPixmap::fromImage(controller_->medallion_image_for(sel))
                   .scaled(selection_badge_->size() * scale, Qt::KeepAspectRatio,
                           Qt::SmoothTransformation);
  badge.setDevicePixelRatio(scale);
  selection_badge_->setPixmap(badge);

  const QString conf_str =
      (n.confidence_visual == ConfidenceVisual::Inferred)
          ? QStringLiteral("inferred")
          : (n.confidence_visual == ConfidenceVisual::Open ? QStringLiteral("open (?)")
                                                           : QStringLiteral("decided"));
  const int hops = (vs.focus_node_index == idx) ? vs.incident_edge_count : n.degree;
  QString summary = QStringLiteral("%1  ·  %2  ·  %3  ·  %4 §7 edge%5")
                        .arg(QString::fromStdString(n.display),
                             QString::fromStdString(n.kind.empty() ? "?" : n.kind),
                             conf_str, QString::number(hops),
                             hops == 1 ? QString() : QStringLiteral("s"));
  if (safe_share_) summary += QStringLiteral("  ·  Safe Share (T0)");
  selection_summary_->setText(summary);
  jump_map_btn_->setEnabled(!n.linked_region_id.empty());
}

void AtlasGraph3DWindow::closeEvent(QCloseEvent* event) {
  ++portrait_fetch_gen_;
  set_auto_orbit(false);
  emit window_closed();
  QWidget::closeEvent(event);
}

}  // namespace rp::dashboard::atlas_graph_3d
