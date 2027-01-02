// AtlasBuildingViewerWindow shortcuts, region/building loading and accessors.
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

namespace rp::dashboard::atlas_buildings {

namespace {

using namespace detail_building_viewer;

int merge_requested_site(RegionBuildingsCatalog& catalog, const BuildingEntry& site) {
  if (site.id.empty() || site.region_id != catalog.region_id) return -1;
  return ensure_building_entry(catalog, site.id, site.title, site.placement_confidence,
                               site.coord_confidence, site.source);
}

}  // namespace

void AtlasBuildingViewerWindow::setup_shortcuts() {
  auto bind = [this](const QKeySequence& seq, auto fn) {
    auto* sc = new QShortcut(seq, this);
    sc->setContext(Qt::WindowShortcut);
    connect(sc, &QShortcut::activated, this, fn);
  };
  bind(QKeySequence(Qt::Key_R), [this]() { reset_camera(); });
  bind(QKeySequence(Qt::Key_W), [this]() { set_wireframe_enabled(!wireframe_enabled()); });
  bind(QKeySequence(Qt::Key_1), [this]() { set_lighting_preset(LightingPreset::Moonlit); });
  bind(QKeySequence(Qt::Key_2), [this]() { set_lighting_preset(LightingPreset::WarmSalon); });
  bind(QKeySequence(Qt::Key_3), [this]() { set_lighting_preset(LightingPreset::Clay); });
  bind(QKeySequence(Qt::Key_4), [this]() { set_lighting_preset(LightingPreset::Dusk); });
  bind(QKeySequence(Qt::Key_0), [this]() { set_camera_view_preset(CameraViewPreset::Iso); });
  bind(QKeySequence(Qt::Key_5), [this]() { set_camera_view_preset(CameraViewPreset::Front); });
  bind(QKeySequence(Qt::Key_6), [this]() { set_camera_view_preset(CameraViewPreset::Right); });
  bind(QKeySequence(Qt::Key_7), [this]() { set_camera_view_preset(CameraViewPreset::Back); });
  bind(QKeySequence(Qt::Key_8), [this]() { set_camera_view_preset(CameraViewPreset::Left); });
  bind(QKeySequence(Qt::Key_9), [this]() { set_camera_view_preset(CameraViewPreset::Top); });
  bind(QKeySequence(Qt::Key_T), [this]() { set_auto_rotate(!auto_rotate()); });
  bind(QKeySequence(Qt::Key_F5), [this]() { reload_current_region(); });
  bind(QKeySequence(Qt::Key_BracketLeft), [this]() { step_building(-1); });
  bind(QKeySequence(Qt::Key_BracketRight), [this]() { step_building(+1); });
  bind(QKeySequence(Qt::Key_I), [this]() { set_info_panel_visible(!is_info_panel_visible()); });
  bind(QKeySequence(Qt::Key_Escape), [this]() {
    if (filter_edit_ && filter_edit_->hasFocus() && !filter_edit_->text().isEmpty()) {
      filter_edit_->clear();
      return;
    }
    close();
  });
}

void AtlasBuildingViewerWindow::set_data_root(std::filesystem::path data_root) {
  data_root_ = std::move(data_root);
}

void AtlasBuildingViewerWindow::set_repo_root(std::filesystem::path repo_root) {
  repo_root_ = std::move(repo_root);
}

void AtlasBuildingViewerWindow::set_models_override_root(std::filesystem::path override_root) {
  override_root_ = std::move(override_root);
  refresh_preview_folders();
}

void AtlasBuildingViewerWindow::load_region(const QString& region_id, const QString& region_title,
                                            const QString& placement_confidence,
                                            const QString& coord_confidence) {
  requested_site_ = {};
  const std::string next_rid = sanitize_slug(region_id.toStdString());
  if (filter_edit_ && next_rid != catalog_.region_id && !filter_edit_->text().isEmpty()) {
    const QSignalBlocker blocker(filter_edit_);
    filter_edit_->clear();
  }
  catalog_ = discover_region_buildings(
      region_id.toStdString(), region_title.toStdString(), placement_confidence.toStdString(),
      coord_confidence.toStdString(), data_root_, repo_root_, override_root_);
  active_building_id_.clear();

  refresh_preview_folders();
  region_title_lbl_->setText(QString::fromStdString(catalog_.region_title));
  if (!catalog_.placement_confidence.empty()) {
    const QString pc = QString::fromStdString(catalog_.placement_confidence);
    placement_chip_->setText(QStringLiteral("Placement: %1").arg(pc));
    placement_chip_->setStyleSheet(conf_chip_style(pc));
    placement_chip_->show();
  } else {
    placement_chip_->hide();
  }
  if (!catalog_.coord_confidence.empty()) {
    const QString cc = QString::fromStdString(catalog_.coord_confidence);
    coord_chip_->setText(QStringLiteral("Coords: %1").arg(cc));
    coord_chip_->setStyleSheet(conf_chip_style(cc));
    coord_chip_->show();
  } else {
    coord_chip_->hide();
  }

  // Pick the first building that actually has a model, else the first entry, else empty state.
  const BuildingEntry* initial = nullptr;
  for (const auto& b : catalog_.buildings) {
    if (b.has_model) {
      initial = &b;
      break;
    }
  }
  if (!initial && !catalog_.buildings.empty()) initial = &catalog_.buildings.front();

  if (initial) {
    select_building(QString::fromStdString(initial->id));
  } else {
    controller_->set_empty_placeholder(
        QStringLiteral("No 3D building model linked yet"),
        QString::fromStdString(catalog_.expected_dir_hint),
        QStringLiteral("Place a local .glb or .gltf file in this folder. Atlas never starts "
                       "Blender or ComfyUI."));
    update_header_for_selection(nullptr);
    update_info_panel(nullptr);
    rebuild_building_cards();
    sync_controls();
  }
}

bool AtlasBuildingViewerWindow::open_building(
    const QString& region_id, const QString& building_id, const QString& region_title,
    const QString& region_placement_confidence, const QString& region_coord_confidence,
    const QString& building_title, const QString& building_placement_confidence,
    const QString& building_coord_confidence, const QString& building_source) {
  const std::string bid = sanitize_slug(building_id.toStdString());
  if (bid.empty()) {
    load_region(region_id, region_title, region_placement_confidence, region_coord_confidence);
    return !active_building_id_.isEmpty();
  }

  const std::string next_rid = sanitize_slug(region_id.toStdString());
  if (filter_edit_ && next_rid != catalog_.region_id && !filter_edit_->text().isEmpty()) {
    const QSignalBlocker blocker(filter_edit_);
    filter_edit_->clear();
  }

  // Always refresh the region catalog so the full region list stays visible in the sidebar.
  catalog_ = discover_region_buildings(
      region_id.toStdString(), region_title.toStdString(),
      region_placement_confidence.toStdString(), region_coord_confidence.toStdString(), data_root_,
      repo_root_, override_root_);
  active_building_id_.clear();

  refresh_preview_folders();
  region_title_lbl_->setText(QString::fromStdString(catalog_.region_title));
  if (!catalog_.placement_confidence.empty()) {
    const QString pc = QString::fromStdString(catalog_.placement_confidence);
    placement_chip_->setText(
        QStringLiteral("Placement: %1")
            .arg(QString::fromStdString(display_building_confidence(catalog_.placement_confidence))));
    placement_chip_->setStyleSheet(conf_chip_style(pc));
    placement_chip_->show();
  } else {
    placement_chip_->hide();
  }
  if (!catalog_.coord_confidence.empty()) {
    const QString cc = QString::fromStdString(catalog_.coord_confidence);
    coord_chip_->setText(
        QStringLiteral("Coords: %1")
            .arg(QString::fromStdString(display_building_confidence(catalog_.coord_confidence))));
    coord_chip_->setStyleSheet(conf_chip_style(cc));
    coord_chip_->show();
  } else {
    coord_chip_->hide();
  }

  requested_site_.region_id = catalog_.region_id;
  requested_site_.id = bid;
  requested_site_.title = building_title.toStdString();
  requested_site_.placement_confidence = building_placement_confidence.toStdString();
  requested_site_.coord_confidence = building_coord_confidence.toStdString();
  requested_site_.source = building_source.toStdString();
  const int idx = merge_requested_site(catalog_, requested_site_);
  if (idx < 0) return false;

  return select_building(QString::fromStdString(catalog_.buildings[static_cast<std::size_t>(idx)].id));
}

bool AtlasBuildingViewerWindow::select_building(const QString& building_id) {
  return select_building_impl(building_id, false);
}

bool AtlasBuildingViewerWindow::select_building_impl(const QString& building_id,
                                                     bool force_reload) {
  const std::string target = sanitize_slug(building_id.toStdString());
  const BuildingEntry* found = nullptr;
  for (const auto& b : catalog_.buildings) {
    if (b.id == target) {
      found = &b;
      break;
    }
  }
  if (!found) return false;

  if (filter_edit_ && !matches_building_filter(*found, filter_edit_->text().toStdString())) {
    const QSignalBlocker blocker(filter_edit_);
    filter_edit_->clear();
  }
  active_building_id_ = QString::fromStdString(found->id);
  const QString expected_file =
      QString::fromStdString(found->display_path.empty()
                                 ? (catalog_.expected_dir_hint + found->id + ".glb")
                                 : found->display_path);
  if (found->has_model) {
    controller_->load_local_model(found->file_path, expected_file, force_reload);
  } else {
    QString detail;
    if (!found->source.empty()) {
      detail = QStringLiteral("Source: %1  ·  ").arg(QString::fromStdString(found->source));
    }
    detail += QString::fromStdString(
        found->status_note.empty()
            ? "Atlas loads local glTF/GLB files only — never starts Blender or ComfyUI."
            : found->status_note +
                  " (Atlas loads local glTF/GLB files only — never starts Blender or ComfyUI.)");
    controller_->set_empty_placeholder(
        QStringLiteral("No 3D building model linked yet — %1")
            .arg(QString::fromStdString(found->title)),
        expected_file, detail);
  }
  update_header_for_selection(found);
  update_info_panel(found);
  if (controller_->has_model() && !controller_->model_loaded() && model_info_.has_bounds) {
    controller_->prime_bounds(model_info_.bounds_min, model_info_.bounds_max);
  }
  rebuild_building_cards();
  sync_controls();
  emit building_selected(QString::fromStdString(catalog_.region_id), active_building_id_);
  return true;
}

bool AtlasBuildingViewerWindow::reload_current_region() {
  if (catalog_.region_id.empty()) {
    if (catalog_.buildings.empty()) return false;
    const auto entry = catalog_.buildings.front();
    if (entry.file_path.empty()) return false;
    std::string verr;
    if (!validate_local_gltf_path(entry.file_path, {}, &verr)) {
      controller_->set_empty_placeholder(QStringLiteral("Invalid local glTF file"),
                                         QString::fromStdString(entry.file_path.string()),
                                         QString::fromStdString(verr));
      update_header_for_selection(nullptr);
      update_info_panel(nullptr);
      sync_controls();
      return false;
    }
    const auto probe = probe_gltf_file(entry.file_path);
    if (!probe.ok) {
      controller_->set_empty_placeholder(QStringLiteral("Invalid local glTF file"),
                                         QString::fromStdString(entry.file_path.string()),
                                         QString::fromStdString(probe.error));
      update_header_for_selection(nullptr);
      update_info_panel(nullptr);
      sync_controls();
      return false;
    }
    auto refreshed = entry;
    refreshed.has_model = true;
    refreshed.file_size_bytes = probe.file_size_bytes;
    refreshed.triangle_count = probe.triangle_count;
    refreshed.status_note = probe.is_binary_glb ? "Local glTF binary" : "Local glTF scene";
    catalog_.buildings = {refreshed};
    return select_building_impl(QString::fromStdString(refreshed.id), true);
  }

  const std::string prev_region_id = catalog_.region_id;
  const std::string prev_region_title = catalog_.region_title;
  const std::string prev_pconf = catalog_.placement_confidence;
  const std::string prev_cconf = catalog_.coord_confidence;
  const QString prev_building_id = active_building_id_;

  catalog_ = discover_region_buildings(prev_region_id, prev_region_title, prev_pconf, prev_cconf,
                                       data_root_, repo_root_, override_root_);
  merge_requested_site(catalog_, requested_site_);

  refresh_preview_folders();
  if (!prev_building_id.isEmpty() &&
      find_building_index(catalog_, prev_building_id.toStdString()) >= 0) {
    return select_building_impl(prev_building_id, true);
  }

  const BuildingEntry* initial = nullptr;
  for (const auto& b : catalog_.buildings) {
    if (b.has_model) {
      initial = &b;
      break;
    }
  }
  if (!initial && !catalog_.buildings.empty()) initial = &catalog_.buildings.front();

  active_building_id_.clear();
  if (initial) {
    return select_building_impl(QString::fromStdString(initial->id), true);
  }

  controller_->set_empty_placeholder(
      QStringLiteral("No 3D building model linked yet"),
      QString::fromStdString(catalog_.expected_dir_hint),
      QStringLiteral("Place a local .glb or .gltf file in this folder. Atlas never starts "
                     "Blender or ComfyUI."));
  update_header_for_selection(nullptr);
  update_info_panel(nullptr);
  rebuild_building_cards();
  sync_controls();
  return true;
}

bool AtlasBuildingViewerWindow::step_building(int delta) {
  if (delta == 0 || catalog_.buildings.empty()) return false;
  const std::string query = filter_edit_ ? filter_edit_->text().toStdString() : std::string();
  const std::vector<int> visible = filter_building_indices(catalog_, query);
  if (visible.empty()) return false;

  const std::string cur_id = active_building_id_.toStdString();
  int cur_pos = -1;
  for (std::size_t i = 0; i < visible.size(); ++i) {
    if (catalog_.buildings[static_cast<std::size_t>(visible[i])].id == cur_id) {
      cur_pos = static_cast<int>(i);
      break;
    }
  }

  const int n = static_cast<int>(visible.size());
  int next_pos = 0;
  if (cur_pos >= 0) {
    next_pos = ((cur_pos + delta) % n + n) % n;
    if (next_pos == cur_pos) return false;
  } else {
    next_pos = delta > 0 ? 0 : (n - 1);
  }

  const int target_idx = visible[static_cast<std::size_t>(next_pos)];
  return select_building(
      QString::fromStdString(catalog_.buildings[static_cast<std::size_t>(target_idx)].id));
}

bool AtlasBuildingViewerWindow::load_local_file(const std::filesystem::path& file_path,
                                                const QString& title, ProvenanceKind provenance) {
  std::string verr;
  if (!validate_local_gltf_path(file_path, {}, &verr)) {
    controller_->set_empty_placeholder(QStringLiteral("Invalid local glTF file"),
                                       QString::fromStdString(file_path.string()),
                                       QString::fromStdString(verr));
    update_header_for_selection(nullptr);
    update_info_panel(nullptr);
    return false;
  }
  const auto probe = probe_gltf_file(file_path);
  if (!probe.ok) {
    controller_->set_empty_placeholder(QStringLiteral("Invalid local glTF file"),
                                       QString::fromStdString(file_path.string()),
                                       QString::fromStdString(probe.error));
    update_header_for_selection(nullptr);
    update_info_panel(nullptr);
    return false;
  }

  BuildingEntry entry;
  entry.id = sanitize_slug(file_path.stem().string());
  entry.title = title.isEmpty() ? humanize_slug(file_path.stem().string()) : title.toStdString();
  entry.region_id = catalog_.region_id.empty() ? "local" : catalog_.region_id;
  entry.file_path = file_path;
  entry.display_path = file_path.filename().string();
  entry.provenance = provenance;
  entry.has_model = true;
  entry.file_size_bytes = probe.file_size_bytes;
  entry.triangle_count = probe.triangle_count;
  entry.status_note = probe.is_binary_glb ? "Local glTF binary" : "Local glTF scene";

  requested_site_ = {};
  catalog_.buildings = {entry};
  if (catalog_.region_title.empty()) catalog_.region_title = "Local Model";
  refresh_preview_folders();
  region_title_lbl_->setText(QString::fromStdString(catalog_.region_title));
  return select_building(QString::fromStdString(entry.id));
}

void AtlasBuildingViewerWindow::set_lighting_preset(LightingPreset preset) {
  controller_->set_lighting_preset(preset);
}

void AtlasBuildingViewerWindow::set_camera_view_preset(CameraViewPreset preset) {
  controller_->set_camera_view_preset(preset);
}

void AtlasBuildingViewerWindow::set_wireframe_enabled(bool enabled) {
  controller_->set_wireframe_enabled(enabled);
}

void AtlasBuildingViewerWindow::set_reduced_motion(bool reduced) {
  controller_->set_reduced_motion(reduced);
}

void AtlasBuildingViewerWindow::set_auto_rotate(bool enabled) {
  controller_->set_auto_rotate(enabled);
}

void AtlasBuildingViewerWindow::reset_camera() { controller_->resetCamera(); }

void AtlasBuildingViewerWindow::set_info_panel_visible(bool visible) {
  info_panel_visible_ = visible;
  if (info_panel_) info_panel_->setVisible(visible);
  sync_controls();
}

bool AtlasBuildingViewerWindow::is_info_panel_visible() const {
  return info_panel_ ? !info_panel_->isHidden() : info_panel_visible_;
}

void AtlasBuildingViewerWindow::set_building_filter(const QString& text) {
  if (!filter_edit_) return;
  if (filter_edit_->text() == text) return;
  filter_edit_->setText(text);
}

QString AtlasBuildingViewerWindow::building_filter() const {
  return filter_edit_ ? filter_edit_->text() : QString();
}

bool AtlasBuildingViewerWindow::quick_ready() const {
  return quick_widget_ && quick_widget_->status() == QQuickWidget::Ready;
}

QString AtlasBuildingViewerWindow::provenance_text() const {
  return provenance_badge_ ? provenance_badge_->text() : QString();
}

QString AtlasBuildingViewerWindow::source_path_text() const {
  return source_file_lbl_ ? source_file_lbl_->text() : QString();
}

QString AtlasBuildingViewerWindow::active_building_title() const {
  return viewer_title_lbl_ ? viewer_title_lbl_->text() : QString();
}

QString AtlasBuildingViewerWindow::active_building_confidence_summary() const {
  QStringList parts;
  if (building_placement_chip_ && !building_placement_chip_->isHidden()) {
    parts << building_placement_chip_->text();
  }
  if (building_coord_chip_ && !building_coord_chip_->isHidden()) {
    parts << building_coord_chip_->text();
  }
  return parts.join(QStringLiteral(" | "));
}

}  // namespace rp::dashboard::atlas_buildings
