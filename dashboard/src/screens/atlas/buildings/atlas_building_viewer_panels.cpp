// AtlasBuildingViewerWindow header, building cards, control state and info panel.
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
#include "screens/atlas/common/atlas_style.hpp"

namespace rp::dashboard::atlas_buildings {

namespace {

using namespace detail_building_viewer;

QString provenance_pill_style(ProvenanceKind kind) {
  switch (kind) {
    case ProvenanceKind::RepoCleared:
      return QStringLiteral(
          "background: @ok_bg; color: @ok; border: 1px solid @ok; "
          "border-radius: @radius_sm; padding: @space_xxs @space_md; font-size: @fs_micro; font-weight: 600;");
    case ProvenanceKind::StagedPreview:
      return QStringLiteral(
          "background: @info_bg; color: @info; border: 1px dashed @info; "
          "border-radius: @radius_sm; padding: @space_xxs @space_md; font-size: @fs_micro; font-weight: 600;");
    case ProvenanceKind::NcInternalOnly:
    case ProvenanceKind::Unknown:
      break;
  }
  return provenance_warning_style();
}

QString format_metres(double m) {
  return QStringLiteral("%1 m").arg(m, 0, 'f', m < 10.0 ? 2 : 1);
}

QString format_bytes(std::uint64_t b) {
  if (b >= 1024ull * 1024ull) {
    return QStringLiteral("%1 MB").arg(static_cast<double>(b) / (1024.0 * 1024.0), 0, 'f', 2);
  }
  if (b >= 1024ull) return QStringLiteral("%1 KB").arg(static_cast<double>(b) / 1024.0, 0, 'f', 1);
  return QStringLiteral("%1 B").arg(b);
}

QString format_tris(int tris) {
  if (tris <= 0) return {};
  if (tris >= 1000) {
    return QStringLiteral("%1k tris").arg(static_cast<double>(tris) / 1000.0, 0, 'f', 1);
  }
  return QStringLiteral("%1 tris").arg(tris);
}

}  // namespace

void AtlasBuildingViewerWindow::update_header_for_selection(const BuildingEntry* entry) {
  const QString rtitle = QString::fromStdString(catalog_.region_title);
  if (!entry) {
    viewer_title_lbl_->setText(
        rtitle.isEmpty() ? QStringLiteral("Building 3D Viewer")
                         : QStringLiteral("Building 3D Viewer — %1").arg(rtitle));
    if (building_placement_chip_) building_placement_chip_->hide();
    if (building_coord_chip_) building_coord_chip_->hide();
    provenance_badge_->setText(QString::fromStdString(provenance_label(ProvenanceKind::NcInternalOnly)));
    atlas::set_style(provenance_badge_, provenance_warning_style());
    source_file_lbl_->setText(
        QStringLiteral("Expected folder: %1  ·  Lazy GPU (Atlas opens fine without viewer)")
            .arg(QString::fromStdString(catalog_.expected_dir_hint)));
    return;
  }

  viewer_title_lbl_->setText(QString::fromStdString(entry->title));

  // Show per-building placement & coordinate confidence verbatim (Rule 3 & Rule 5: "?" when unknown).
  if (building_placement_chip_) {
    const QString pc_raw = QString::fromStdString(entry->placement_confidence);
    building_placement_chip_->setText(
        QStringLiteral("Site: %1")
            .arg(QString::fromStdString(display_building_confidence(entry->placement_confidence))));
    building_placement_chip_->setStyleSheet(conf_chip_style(pc_raw));
    building_placement_chip_->show();
  }
  if (building_coord_chip_) {
    const QString cc_raw = QString::fromStdString(entry->coord_confidence);
    building_coord_chip_->setText(
        QStringLiteral("Spot: %1")
            .arg(QString::fromStdString(display_building_confidence(entry->coord_confidence))));
    building_coord_chip_->setStyleSheet(conf_chip_style(cc_raw));
    building_coord_chip_->show();
  }

  provenance_badge_->setText(QString::fromStdString(provenance_label(entry->provenance)));
  atlas::set_style(provenance_badge_, provenance_pill_style(entry->provenance));

  const QString src_suffix =
      entry->source.empty()
          ? QString()
          : QStringLiteral("  ·  %1").arg(QString::fromStdString(entry->source));
  if (entry->has_model) {
    const QString tris = format_tris(entry->triangle_count);
    source_file_lbl_->setText(
        QStringLiteral("Source file: %1%2%3")
            .arg(QString::fromStdString(entry->display_path),
                 tris.isEmpty() ? QString() : QStringLiteral(" (") + tris + QStringLiteral(")"),
                 src_suffix));
  } else {
    const QString expected =
        QString::fromStdString(entry->display_path.empty()
                                   ? (catalog_.expected_dir_hint + entry->id + ".glb")
                                   : entry->display_path);
    source_file_lbl_->setText(
        QStringLiteral("No glTF yet · Expected: %1%2").arg(expected, src_suffix));
  }
}

void AtlasBuildingViewerWindow::rebuild_building_cards() {
  while (cards_layout_->count() > 0) {
    QLayoutItem* item = cards_layout_->takeAt(0);
    if (QWidget* w = item->widget()) {
      w->hide();
      w->deleteLater();
    }
    delete item;
  }
  visible_building_card_count_ = 0;

  if (catalog_.buildings.empty()) {
    auto* empty_card = new QFrame(cards_layout_->parentWidget());
    atlas::set_style(empty_card, QStringLiteral(
        "QFrame { background: @surface; border: 1px dashed @border_strong; border-radius: @radius_md; }"));
    auto* el = new QVBoxLayout(empty_card);
    ui::theme_gaps(empty_card, el, nullptr, {"space_lg"});
    auto* lbl = new QLabel(
        QStringLiteral("No 3D buildings in this region yet.\n\nExpected folder:\n%1")
            .arg(QString::fromStdString(catalog_.expected_dir_hint)),
        empty_card);
    lbl->setWordWrap(true);
    atlas::set_style(lbl, QStringLiteral("color: @text_secondary; font-size: @fs_caption; border: none;"));
    el->addWidget(lbl);
    cards_layout_->addWidget(empty_card);
    cards_layout_->addStretch(1);
    return;
  }

  const QString filter_q = filter_edit_ ? filter_edit_->text() : QString();
  const std::vector<int> visible_indices =
      filter_building_indices(catalog_, filter_q.toStdString());

  if (visible_indices.empty()) {
    auto* empty_card = new QFrame(cards_layout_->parentWidget());
    atlas::set_style(empty_card, QStringLiteral(
        "QFrame { background: @surface; border: 1px dashed @border_strong; border-radius: @radius_md; }"));
    auto* el = new QVBoxLayout(empty_card);
    ui::theme_gaps(empty_card, el, nullptr, {"space_lg"});
    auto* lbl = new QLabel(
        QStringLiteral("No buildings match \"%1\".").arg(filter_q.trimmed()), empty_card);
    lbl->setWordWrap(true);
    atlas::set_style(lbl, QStringLiteral("color: @text_secondary; font-size: @fs_caption; border: none;"));
    el->addWidget(lbl);
    cards_layout_->addWidget(empty_card);
    cards_layout_->addStretch(1);
    return;
  }

  for (const int idx : visible_indices) {
    const auto& b = catalog_.buildings[static_cast<std::size_t>(idx)];
    const bool is_active = (active_building_id_.toStdString() == b.id);
    auto* card = new QPushButton(cards_layout_->parentWidget());
    card->setCursor(Qt::PointingHandCursor);
    atlas::set_style(card,
        is_active
            ? QStringLiteral(
                  "QPushButton { text-align: left; background: @accent_soft; color: @text; "
                  "border: 2px solid @accent; border-radius: @radius_md; padding: @space_md @space_lg; }")
            : QStringLiteral(
                  "QPushButton { text-align: left; background: @surface; color: @text_secondary; "
                  "border: 1px solid @border; border-radius: @radius_md; padding: @space_md @space_lg; }"
                  "QPushButton:hover { background: @surface_hover; border-color: @border_strong; }"));

    QString subtitle;
    if (b.has_model) {
      QString fname = QString::fromStdString(b.file_path.filename().string());
      if (fname.startsWith(QStringLiteral("draft_")) && !b.source.empty()) {
        fname = QString::fromStdString(b.source).section(QStringLiteral(" | "), 0, 0)
                    .section(QLatin1Char('/'), -1);
      }
      const QString tris = format_tris(b.triangle_count);
      subtitle = tris.isEmpty() ? fname : QStringLiteral("%1 · %2").arg(fname, tris);
    } else {
      subtitle = QString::fromStdString(b.status_note.empty() ? "No glTF yet" : b.status_note);
    }
    const QString status_tag =
        b.has_model
            ? (is_active ? QStringLiteral("[Viewing in 3D]") : QStringLiteral("[Open 3D]"))
            : (is_active ? QStringLiteral("[Selected · Pending]")
                         : QStringLiteral("[No glTF Yet]"));
    const QString conf_tag =
        QStringLiteral("%1 / %2")
            .arg(QString::fromStdString(display_building_confidence(b.placement_confidence)),
                 QString::fromStdString(display_building_confidence(b.coord_confidence)));

    const auto title = QString::fromStdString(b.title);
    const auto status = QStringLiteral("%1  ·  %2").arg(status_tag, conf_tag);
    const auto full = QStringLiteral("%1\n%2\n%3").arg(title, subtitle, status);
    card->setToolTip(full);
    card->setAccessibleName(full);
    card->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Fixed);
    const auto fit = [card](const QString& line) {
      // Allow for padding and the vertical scroll bar in the fixed 285 px sidebar.
      return card->fontMetrics().elidedText(line, Qt::ElideRight, 207);
    };
    card->setText(QStringLiteral("%1\n%2\n%3").arg(fit(title), fit(subtitle), fit(status)));
    const QString bid = QString::fromStdString(b.id);
    connect(card, &QPushButton::clicked, this, [this, bid]() { select_building(bid); });
    cards_layout_->addWidget(card);
    ++visible_building_card_count_;
  }
  cards_layout_->addStretch(1);
}

void AtlasBuildingViewerWindow::sync_controls() {
  syncing_ui_ = true;
  const LightingPreset lp = controller_->lighting_preset();
  if (dusk_btn_) {
    dusk_btn_->setChecked(lp == LightingPreset::Dusk);
  }
  if (moonlit_btn_) {
    moonlit_btn_->setChecked(lp == LightingPreset::Moonlit);
  }
  if (warm_btn_) {
    warm_btn_->setChecked(lp == LightingPreset::WarmSalon);
  }
  if (clay_btn_) {
    clay_btn_->setChecked(lp == LightingPreset::Clay);
  }
  if (wire_btn_) {
    wire_btn_->setChecked(controller_->wireframe_enabled());
  }
  if (rotate_btn_) {
    rotate_btn_->setEnabled(!controller_->reduced_motion() && controller_->has_model() &&
                            controller_->model_error().isEmpty());
    rotate_btn_->setChecked(controller_->auto_rotate());
  }
  if (motion_btn_) {
    const bool reduced = controller_->reduced_motion();
    motion_btn_->setChecked(reduced);
    motion_btn_->setText(reduced ? QStringLiteral("Motion: Off") : QStringLiteral("Motion: On"));
  }
  if (info_btn_) {
    const bool visible = is_info_panel_visible();
    info_btn_->setChecked(visible);
  }
  if (reload_btn_) {
    reload_btn_->setEnabled(!catalog_.region_id.empty() || !catalog_.buildings.empty());
  }
  const int vp = controller_->active_view_preset_int();
  auto sync_cam = [&](QPushButton* btn, CameraViewPreset preset) {
    if (!btn) return;
    const bool active = (vp == static_cast<int>(preset));
    btn->setChecked(active);
  };
  sync_cam(cam_iso_btn_, CameraViewPreset::Iso);
  sync_cam(cam_front_btn_, CameraViewPreset::Front);
  sync_cam(cam_right_btn_, CameraViewPreset::Right);
  sync_cam(cam_back_btn_, CameraViewPreset::Back);
  sync_cam(cam_left_btn_, CameraViewPreset::Left);
  sync_cam(cam_top_btn_, CameraViewPreset::Top);

  const bool can_step = visible_building_card_count_ > 1;
  if (prev_building_btn_) prev_building_btn_->setEnabled(can_step);
  if (next_building_btn_) next_building_btn_->setEnabled(can_step);
  syncing_ui_ = false;
}

void AtlasBuildingViewerWindow::update_info_panel(const BuildingEntry* entry) {
  model_info_ = BuildingModelInfo{};
  if (!info_panel_) return;
  const ProvenanceKind prov = entry ? entry->provenance : ProvenanceKind::NcInternalOnly;
  info_prov_pill_->setText(QString::fromStdString(provenance_label(prov)));
  atlas::set_style(info_prov_pill_, provenance_pill_style(prov));

  if (!entry || !entry->has_model) {
    info_tris_lbl_->setText(QStringLiteral("—  (no model file)"));
    info_lods_lbl_->setText(QStringLiteral("—"));
    info_size_lbl_->setText(QStringLiteral("—"));
    ui::set_themed_html(info_stats_lbl_,
                        QStringLiteral("<span style='color:@muted'>No model selected.</span>"));
    return;
  }

  model_info_ = describe_model_file(entry->file_path);
  // The CPU preview only decodes a bounded prefix. Its extents can exclude
  // whole districts. Let the runtime loader frame the complete scene instead.
  const bool partial = model_info_.ok && entry->triangle_count > model_info_.triangles;
  if (partial) {
    model_info_.triangles = entry->triangle_count;
    model_info_.has_bounds = false;
  }
  const BuildingModelInfo& mi = model_info_;

  QString tris = mi.triangles > 0 ? QString::number(mi.triangles) : QStringLiteral("?");
  tris += QStringLiteral("  ·  %1").arg(format_bytes(mi.file_size_bytes));
  if (mi.material_count > 0) tris += QStringLiteral("  ·  %1 materials").arg(mi.material_count);
  if (mi.triangles > kLod0MaxTriangles) {
    tris += QStringLiteral("\nover the %1 LOD0 budget").arg(kLod0MaxTriangles);
  }
  if (!mi.ok && !mi.error.empty()) {
    tris += QStringLiteral("\nmesh read: %1").arg(QString::fromStdString(mi.error));
  }
  info_tris_lbl_->setText(tris);

  QStringList lods;
  for (int i = 0; i < 3; ++i) {
    if (!mi.lods.has(i)) {
      lods << QStringLiteral("LOD%1  missing").arg(i);
      continue;
    }
    lods << QStringLiteral("LOD%1  %2").arg(i).arg(
        mi.lod_triangles[i] >= 0 ? QStringLiteral("%1 tris").arg(mi.lod_triangles[i])
                                 : QStringLiteral("unreadable"));
  }
  info_lods_lbl_->setText(QStringLiteral("%1 of 3 present\n").arg(mi.lods.count()) +
                          lods.join(QStringLiteral("\n")));

  if (mi.has_bounds) {
    info_size_lbl_->setText(QStringLiteral("%1 × %2 footprint\n%3 tall")
                                .arg(format_metres(mi.size_m.x), format_metres(mi.size_m.z),
                                     format_metres(mi.size_m.y)));
  } else {
    info_size_lbl_->setText(partial ? QStringLiteral("Full scene exceeds preview limit")
                                    : QStringLiteral("? (mesh not readable)"));
  }

  if (mi.stats.present()) {
    QString html = QStringLiteral("<span style='color:@muted'>%1</span><table cellspacing='0' "
                                  "cellpadding='1'>")
                       .arg(QString::fromStdString(mi.stats.path.filename().string()).toHtmlEscaped());
    for (const auto& [k, v] : mi.stats.fields) {
      html += QStringLiteral("<tr><td style='color:@text_secondary'>%1&nbsp;&nbsp;</td>"
                             "<td style='color:@text'>%2</td></tr>")
                  .arg(QString::fromStdString(k).toHtmlEscaped(),
                       QString::fromStdString(v).toHtmlEscaped());
    }
    html += QStringLiteral("</table>");
    ui::set_themed_html(info_stats_lbl_, html);
  } else if (!mi.stats_error.empty()) {
    ui::set_themed_html(info_stats_lbl_,
                        QStringLiteral("<span style='color:@warn'>stats file unreadable: %1</span>")
                            .arg(QString::fromStdString(mi.stats_error).toHtmlEscaped()));
  } else {
    ui::set_themed_html(
        info_stats_lbl_, QStringLiteral("<span style='color:@muted'>No stats.json beside this model.</span>"));
  }
}

QString AtlasBuildingViewerWindow::info_triangles_text() const {
  return info_tris_lbl_ ? info_tris_lbl_->text() : QString();
}
QString AtlasBuildingViewerWindow::info_lods_text() const {
  return info_lods_lbl_ ? info_lods_lbl_->text() : QString();
}
QString AtlasBuildingViewerWindow::info_size_text() const {
  return info_size_lbl_ ? info_size_lbl_->text() : QString();
}
QString AtlasBuildingViewerWindow::info_provenance_text() const {
  return info_prov_pill_ ? info_prov_pill_->text() : QString();
}
QString AtlasBuildingViewerWindow::info_stats_text() const {
  return info_stats_lbl_ ? info_stats_lbl_->text() : QString();
}

void AtlasBuildingViewerWindow::closeEvent(QCloseEvent* event) {
  controller_->set_auto_rotate(false);
  emit window_closed();
  QWidget::closeEvent(event);
}

}  // namespace rp::dashboard::atlas_buildings
