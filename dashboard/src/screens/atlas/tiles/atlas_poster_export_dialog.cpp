#include "atlas_poster_export.hpp"
#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/common/atlas_today.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QDate>
#include <QFileDialog>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QRadioButton>
#include <QSpinBox>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <utility>

namespace rp::dashboard::atlas_tiles {

using rp::dashboard::atlas::AtlasMapWidget;

// ===========================================================================
// AtlasPosterExportDialog
// ===========================================================================

AtlasPosterExportDialog::AtlasPosterExportDialog(AtlasMapWidget* map,
                                                 AtlasPlatePyramid* pyramid,
                                                 std::filesystem::path repo_root,
                                                 std::filesystem::path data_root,
                                                 QString focus_label,
                                                 QWidget* parent)
    : QDialog(parent),
      map_(map),
      pyramid_(pyramid),
      repo_root_(std::move(repo_root)),
      data_root_(std::move(data_root)),
      focus_label_(std::move(focus_label)),
      date_iso_(atlas::today().toString(Qt::ISODate)) {
  setWindowTitle(QStringLiteral("Export Lore Atlas Poster"));
  setModal(true);
  setMinimumWidth(540);

  if (map_ && map_->height() > 0) {
    aspect_ratio_ = static_cast<double>(std::max(1, map_->width())) /
                    static_cast<double>(std::max(1, map_->height()));
  }

  exporter_ = new AtlasPosterExporter(this);

  atlas::set_style(this, QStringLiteral(
      "QDialog { background: @bg; color: @text; }"
      "QGroupBox { background: @surface; border: 1px solid @border; border-radius: @radius_md; "
      "margin-top: @fs_small; padding: @space_md; font-weight: bold; color: @text; }"
      "QGroupBox::title { subcontrol-origin: margin; left: @space_md; padding: 0 @space_xs; }"
      "QLabel { background: transparent; color: @text; }"
      "QRadioButton, QCheckBox { background: transparent; color: @text; spacing: @space_sm; }"
      "QRadioButton:disabled, QCheckBox:disabled { color: @disabled_text; }"
      "QLineEdit, QSpinBox { background: @surface_alt; color: @text; border: 1px solid @border; "
      "border-radius: @radius_xs; padding: @space_xs @space_sm; }"
      "QLineEdit:focus, QSpinBox:focus { border-color: @accent; }"
      "QProgressBar { background: @surface_alt; border: 1px solid @border; "
      "border-radius: @radius_xs; text-align: center; color: @text; min-height: @fs_title; }"
      "QProgressBar::chunk { background: @accent_soft; border-radius: @radius_xs; }"
      "QPushButton { background: @button_bg; color: @button_text; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_sm @space_lg; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; border-color: @accent; }"
      "QPushButton:focus { border-color: @accent; }"
      "QPushButton#posterPrimaryBtn:enabled { background: @accent; color: @accent_text; "
      "border-color: @accent; }"
      "QPushButton#posterPrimaryBtn:enabled:hover { background: @accent_hover; }"
      "QPushButton:disabled, QSpinBox:disabled, QLineEdit:disabled { background: @disabled_bg; "
      "color: @disabled_text; border-color: @border; }"));

  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_md", {"space_lg"});

  auto* hdr = new QLabel(
      QStringLiteral("Render the current Lore Atlas map view off-screen using CPU QPainter and the "
                     "validated plate pyramid. Saves PNGs strictly outside the repository."),
      this);
  hdr->setWordWrap(true);
  atlas::set_style(hdr, QStringLiteral("color: @text_secondary; font-size: @fs_small;"));
  root->addWidget(hdr);

  // Resolution / Size box
  auto* size_box = new QGroupBox(QStringLiteral("Resolution"), this);
  auto* size_l = new QVBoxLayout(size_box);
  ui::theme_gaps(size_box, size_l, "space_sm");

  auto* preset_row = new QHBoxLayout();
  radio_2x_ = new QRadioButton(QStringLiteral("2× current view"), size_box);
  radio_4x_ = new QRadioButton(QStringLiteral("4× poster (hi-res)"), size_box);
  radio_custom_ = new QRadioButton(QStringLiteral("Custom size"), size_box);
  radio_2x_->setChecked(true);
  preset_row->addWidget(radio_2x_);
  preset_row->addWidget(radio_4x_);
  preset_row->addWidget(radio_custom_);
  preset_row->addStretch(1);
  size_l->addLayout(preset_row);

  auto* custom_row = new QHBoxLayout();
  custom_row->addWidget(new QLabel(QStringLiteral("Width:"), size_box));
  width_spin_ = new QSpinBox(size_box);
  width_spin_->setRange(kMinPosterSidePx, kMaxPosterSidePx);
  width_spin_->setSingleStep(64);
  width_spin_->setValue(2560);
  width_spin_->setSuffix(QStringLiteral(" px"));
  custom_row->addWidget(width_spin_);

  custom_row->addWidget(new QLabel(QStringLiteral("Height:"), size_box));
  height_spin_ = new QSpinBox(size_box);
  height_spin_->setRange(kMinPosterSidePx, kMaxPosterSidePx);
  height_spin_->setSingleStep(64);
  height_spin_->setValue(1440);
  height_spin_->setSuffix(QStringLiteral(" px"));
  custom_row->addWidget(height_spin_);

  lock_aspect_chk_ = new QCheckBox(QStringLiteral("Lock viewport aspect"), size_box);
  lock_aspect_chk_->setChecked(true);
  custom_row->addWidget(lock_aspect_chk_);
  custom_row->addStretch(1);
  size_l->addLayout(custom_row);

  size_summary_label_ = new QLabel(size_box);
  atlas::set_style(size_summary_label_, QStringLiteral("color: @info; font-size: @fs_caption;"));
  size_l->addWidget(size_summary_label_);
  root->addWidget(size_box);

  // Content & Safe Share box
  auto* opt_box = new QGroupBox(QStringLiteral("Layers && Safety"), this);
  auto* opt_l = new QVBoxLayout(opt_box);
  ui::theme_gaps(opt_box, opt_l, "space_sm");

  legend_chk_ = new QCheckBox(QStringLiteral("Include confidence legend"), opt_box);
  legend_chk_->setChecked(true);
  opt_l->addWidget(legend_chk_);

  safe_share_chk_ = new QCheckBox(
      QStringLiteral("Safe Share: mask all non-T0 / unknown-tier portraits (Rule 7)"), opt_box);
  const bool map_safe = map_ && map_->safe_share();
  safe_share_chk_->setChecked(map_safe);
  if (map_safe) {
    // When Safe Share is active on the map, keep it enforced in the export!
    safe_share_chk_->setEnabled(false);
  }
  opt_l->addWidget(safe_share_chk_);

  safe_note_label_ = new QLabel(opt_box);
  safe_note_label_->setWordWrap(true);
  safe_note_label_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
  atlas::set_style(safe_note_label_, QStringLiteral("color: @muted; font-size: @fs_caption;"));
  opt_l->addWidget(safe_note_label_);

  caption_preview_label_ = new QLabel(opt_box);
  caption_preview_label_->setWordWrap(true);
  caption_preview_label_->setSizePolicy(QSizePolicy::Preferred, QSizePolicy::Minimum);
  atlas::set_style(caption_preview_label_, QStringLiteral(
      "background: @surface_alt; border: 1px solid @border; border-radius: @radius_xs; "
      "padding: @space_sm @space_md; color: @text; font-family: monospace; font-size: @fs_caption;"));
  opt_l->addWidget(caption_preview_label_);
  root->addWidget(opt_box);

  // Output path box
  auto* path_box = new QGroupBox(QStringLiteral("Output PNG (outside repo)"), this);
  auto* path_l = new QHBoxLayout(path_box);
  path_edit_ = new QLineEdit(path_box);
  browse_btn_ = new QPushButton(QStringLiteral("Browse…"), path_box);
  path_l->addWidget(path_edit_, 1);
  path_l->addWidget(browse_btn_);
  root->addWidget(path_box);

  // Progress & status (always laid out so showing progress never squishes controls above).
  progress_bar_ = new QProgressBar(this);
  progress_bar_->setRange(0, 100);
  progress_bar_->setValue(0);
  progress_bar_->setFormat(QStringLiteral("%p%"));
  root->addWidget(progress_bar_);

  status_label_ = new QLabel(this);
  status_label_->setWordWrap(true);
  status_label_->setMinimumHeight(34);
  atlas::set_style(status_label_, QStringLiteral("color: @text_secondary; font-size: @fs_small;"));
  root->addWidget(status_label_);

  // Action buttons
  auto* btn_row = new QHBoxLayout();
  copy_path_btn_ = new QPushButton(QStringLiteral("Copy Path"), this);
  copy_path_btn_->setVisible(false);
  export_btn_ = new QPushButton(QStringLiteral("Export PNG"), this);
  export_btn_->setObjectName(QStringLiteral("posterPrimaryBtn"));
  cancel_btn_ = new QPushButton(QStringLiteral("Close"), this);
  btn_row->addWidget(copy_path_btn_);
  btn_row->addStretch(1);
  btn_row->addWidget(cancel_btn_);
  btn_row->addWidget(export_btn_);
  root->addLayout(btn_row);

  // Wiring
  auto sync_custom_enabled = [this]() {
    const bool is_custom = radio_custom_->isChecked();
    width_spin_->setEnabled(is_custom);
    height_spin_->setEnabled(is_custom);
    lock_aspect_chk_->setEnabled(is_custom);
    refresh_default_filename_if_untouched();
    update_preview_labels();
  };
  connect(radio_2x_, &QRadioButton::toggled, this, sync_custom_enabled);
  connect(radio_4x_, &QRadioButton::toggled, this, sync_custom_enabled);
  connect(radio_custom_, &QRadioButton::toggled, this, sync_custom_enabled);

  connect(width_spin_, &QSpinBox::valueChanged, this, [this](int w) {
    if (!updating_size_ && lock_aspect_chk_->isChecked() && aspect_ratio_ > 0.05) {
      updating_size_ = true;
      height_spin_->setValue(std::clamp(static_cast<int>(std::llround(w / aspect_ratio_)),
                                        kMinPosterSidePx, kMaxPosterSidePx));
      updating_size_ = false;
    }
    refresh_default_filename_if_untouched();
    update_preview_labels();
  });
  connect(height_spin_, &QSpinBox::valueChanged, this, [this](int h) {
    if (!updating_size_ && lock_aspect_chk_->isChecked() && aspect_ratio_ > 0.05) {
      updating_size_ = true;
      width_spin_->setValue(std::clamp(static_cast<int>(std::llround(h * aspect_ratio_)),
                                       kMinPosterSidePx, kMaxPosterSidePx));
      updating_size_ = false;
    }
    refresh_default_filename_if_untouched();
    update_preview_labels();
  });
  connect(legend_chk_, &QCheckBox::toggled, this, [this]() { update_preview_labels(); });
  connect(safe_share_chk_, &QCheckBox::toggled, this, [this]() {
    refresh_default_filename_if_untouched();
    update_preview_labels();
  });
  connect(path_edit_, &QLineEdit::textEdited, this, [this]() {
    path_user_edited_ = true;
    update_preview_labels();
  });
  connect(browse_btn_, &QPushButton::clicked, this, &AtlasPosterExportDialog::on_browse);
  connect(copy_path_btn_, &QPushButton::clicked, this, [this]() {
    if (!last_saved_path_.isEmpty()) {
      if (auto* cb = QApplication::clipboard()) cb->setText(last_saved_path_);
      status_label_->setText(QStringLiteral("Copied path: %1").arg(last_saved_path_));
    }
  });
  connect(export_btn_, &QPushButton::clicked, this, &AtlasPosterExportDialog::start_export_now);
  connect(cancel_btn_, &QPushButton::clicked, this, [this]() {
    if (exporter_->running()) {
      exporter_->cancel();
      status_label_->setText(QStringLiteral("Cancelling export…"));
    } else {
      close();
    }
  });

  connect(exporter_, &AtlasPosterExporter::progress_changed, this,
          [this](int pct, const QString& stage) {
            progress_bar_->setVisible(true);
            progress_bar_->setValue(pct);
            status_label_->setText(stage);
          });
  connect(exporter_, &AtlasPosterExporter::finished, this,
          [this](bool ok, const QString& saved_path, const QString& error) {
            set_controls_enabled(true);
            cancel_btn_->setText(QStringLiteral("Close"));
            if (ok) {
              last_saved_path_ = saved_path;
              progress_bar_->setValue(100);
              atlas::set_style(status_label_, QStringLiteral("color: @ok; font-size: @fs_small;"));
              status_label_->setText(QStringLiteral("Saved poster to: %1").arg(saved_path));
              copy_path_btn_->setVisible(true);
            } else {
              atlas::set_style(status_label_, QStringLiteral("color: @error; font-size: @fs_small;"));
              status_label_->setText(QStringLiteral("Export failed: %1").arg(error));
            }
            emit export_finished(ok, saved_path, error);
          });

  sync_custom_enabled();
}

AtlasPosterExportDialog::~AtlasPosterExportDialog() {
  if (exporter_) exporter_->cancel();
}

PosterExportSpec AtlasPosterExportDialog::build_spec() const {
  PosterExportSpec s;
  if (radio_4x_->isChecked()) {
    s.preset = PosterSizePreset::Scale4x;
  } else if (radio_custom_->isChecked()) {
    s.preset = PosterSizePreset::Custom;
  } else {
    s.preset = PosterSizePreset::Scale2x;
  }
  s.viewport_w = map_ ? std::max(64, map_->width()) : 1100;
  s.viewport_h = map_ ? std::max(64, map_->height()) : 700;
  s.custom_w = width_spin_->value();
  s.custom_h = height_spin_->value();
  s.include_legend = legend_chk_->isChecked();
  s.safe_share = safe_share_chk_->isChecked() || (map_ && map_->safe_share());
  s.date_iso = date_iso_.toStdString();
  s.focus_label = focus_label_.toStdString();
  if (map_) {
    s.view = map_->view_state();
    s.plate_sha256 = map_->plate_validation().actual_sha256.empty()
                         ? map_->model().plate.sha256
                         : map_->plate_validation().actual_sha256;
    const QImage plate = map_->validated_plate();
    s.plate_w = !plate.isNull() ? plate.width() : map_->model().plate.width;
    s.plate_h = !plate.isNull() ? plate.height() : map_->model().plate.height;
  }
  return s;
}

void AtlasPosterExportDialog::refresh_default_filename_if_untouched() {
  if (path_user_edited_) return;
  const PosterExportSpec spec = build_spec();
  const auto full = default_poster_export_dir(data_root_) / default_poster_filename(spec);
  path_edit_->setText(QString::fromStdString(full.string()));
}

void AtlasPosterExportDialog::update_preview_labels() {
  const PosterExportSpec spec = build_spec();
  const PosterGeometry geom = compute_poster_geometry(spec);

  if (geom.valid) {
    size_summary_label_->setText(
        QStringLiteral("Output: %1 × %2 px  (map %1 × %3 px + %4 px caption bar)")
            .arg(geom.out_w)
            .arg(geom.out_h)
            .arg(geom.map_h)
            .arg(geom.caption_h));
    const PosterCaption cap = format_poster_caption(spec, geom);
    caption_preview_label_->setText(
        QStringLiteral("[%1]  %2  |  %3")
            .arg(QString::fromStdString(cap.badge_text), QString::fromStdString(cap.left_text),
                 QString::fromStdString(cap.right_text)));
  } else {
    size_summary_label_->setText(QString::fromStdString(geom.error));
    caption_preview_label_->setText(QStringLiteral("[INTERNAL ONLY]"));
  }

  if (spec.safe_share) {
    safe_note_label_->setText(QStringLiteral(
        "Safe Share is ON: portraits not provably T0 stay masked in the exported PNG."));
    atlas::set_style(safe_note_label_, QStringLiteral("color: @warn; font-size: @fs_caption;"));
  } else {
    safe_note_label_->setText(QStringLiteral(
        "Safe Share is OFF: cached full portraits render as shown on screen. Always marked INTERNAL ONLY."));
    atlas::set_style(safe_note_label_, QStringLiteral("color: @muted; font-size: @fs_caption;"));
  }

  std::string path_err;
  const bool path_ok =
      validate_poster_export_path(std::filesystem::path(path_edit_->text().trimmed().toStdString()),
                                  repo_root_, &path_err);
  const bool plate_ok = map_ && map_->plate_valid();
  if (!plate_ok) {
    atlas::set_style(status_label_, QStringLiteral("color: @error; font-size: @fs_small;"));
    status_label_->setText(
        QStringLiteral("Map plate has not passed SHA-256 validation; export is disabled (Rule 6)."));
  } else if (!path_ok) {
    atlas::set_style(status_label_, QStringLiteral("color: @error; font-size: @fs_small;"));
    status_label_->setText(QString::fromStdString(path_err));
  } else if (!exporter_->running() && last_saved_path_.isEmpty()) {
    atlas::set_style(status_label_, QStringLiteral("color: @text_secondary; font-size: @fs_small;"));
    status_label_->setText(QStringLiteral("Ready to export."));
  }
  export_btn_->setEnabled(plate_ok && geom.valid && path_ok && !exporter_->running());
}

void AtlasPosterExportDialog::set_controls_enabled(bool enabled) {
  radio_2x_->setEnabled(enabled);
  radio_4x_->setEnabled(enabled);
  radio_custom_->setEnabled(enabled);
  const bool custom = enabled && radio_custom_->isChecked();
  width_spin_->setEnabled(custom);
  height_spin_->setEnabled(custom);
  lock_aspect_chk_->setEnabled(custom);
  legend_chk_->setEnabled(enabled);
  if (!(map_ && map_->safe_share())) {
    safe_share_chk_->setEnabled(enabled);
  }
  path_edit_->setEnabled(enabled);
  browse_btn_->setEnabled(enabled);
  export_btn_->setEnabled(enabled);
}

void AtlasPosterExportDialog::on_browse() {
  const auto def_dir = default_poster_export_dir(data_root_);
  std::error_code ec;
  std::filesystem::create_directories(def_dir, ec);
  const QString start = path_edit_->text().trimmed().isEmpty()
                            ? QString::fromStdString(def_dir.string())
                            : path_edit_->text().trimmed();
  const QString picked = QFileDialog::getSaveFileName(
      this, QStringLiteral("Save Lore Atlas Poster PNG"), start,
      QStringLiteral("PNG Images (*.png)"));
  if (!picked.isEmpty()) {
    QString final_path = picked;
    if (!final_path.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)) {
      final_path += QStringLiteral(".png");
    }
    path_user_edited_ = true;
    path_edit_->setText(final_path);
    update_preview_labels();
  }
}

void AtlasPosterExportDialog::set_preset(PosterSizePreset preset) {
  if (preset == PosterSizePreset::Scale4x) {
    radio_4x_->setChecked(true);
  } else if (preset == PosterSizePreset::Custom) {
    radio_custom_->setChecked(true);
  } else {
    radio_2x_->setChecked(true);
  }
}

void AtlasPosterExportDialog::set_custom_size(int w, int h) {
  lock_aspect_chk_->setChecked(false);
  radio_custom_->setChecked(true);
  width_spin_->setValue(w);
  height_spin_->setValue(h);
}

void AtlasPosterExportDialog::set_include_legend(bool include) {
  legend_chk_->setChecked(include);
}

void AtlasPosterExportDialog::set_safe_share_override(bool safe_share) {
  if (map_ && map_->safe_share() && !safe_share) return;  // never weaken map Safe Share
  safe_share_chk_->setChecked(safe_share);
}

void AtlasPosterExportDialog::set_output_path(const QString& path) {
  path_user_edited_ = true;
  path_edit_->setText(path);
  update_preview_labels();
}

QString AtlasPosterExportDialog::output_path() const {
  return path_edit_ ? path_edit_->text().trimmed() : QString();
}

int AtlasPosterExportDialog::progress_value() const {
  return progress_bar_ ? progress_bar_->value() : 0;
}

QString AtlasPosterExportDialog::status_text() const {
  return status_label_ ? status_label_->text() : QString();
}

void AtlasPosterExportDialog::start_export_now() {
  if (!map_ || !map_->plate_valid()) {
    update_preview_labels();
    return;
  }
  const PosterExportSpec spec = build_spec();
  const std::filesystem::path target(path_edit_->text().trimmed().toStdString());
  std::string path_err;
  if (!validate_poster_export_path(target, repo_root_, &path_err)) {
    atlas::set_style(status_label_, QStringLiteral("color: @error; font-size: @fs_small;"));
    status_label_->setText(QString::fromStdString(path_err));
    return;
  }

  last_saved_path_.clear();
  copy_path_btn_->setVisible(false);
  progress_bar_->setVisible(true);
  progress_bar_->setValue(2);
  atlas::set_style(status_label_, QStringLiteral("color: @info; font-size: @fs_small;"));
  status_label_->setText(QStringLiteral("Starting off-thread poster render…"));
  set_controls_enabled(false);
  cancel_btn_->setText(QStringLiteral("Cancel"));

  AtlasMapWidget::ExportSnapshot map_snap = map_->capture_export_snapshot();
  PyramidSnapshot pyr_snap = pyramid_ ? pyramid_->snapshot() : PyramidSnapshot{};
  exporter_->start_export(std::move(map_snap), std::move(pyr_snap), spec, target, repo_root_);
}

}  // namespace rp::dashboard::atlas_tiles
