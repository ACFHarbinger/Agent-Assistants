#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_char_sheet_export_detail.hpp"
#include "screens/atlas/common/atlas_today.hpp"

namespace rp::dashboard::atlas_shell {

using namespace detail_atlas_char_sheet_export;

AtlasCharacterSheetExporter::AtlasCharacterSheetExporter(QObject* parent) : QObject(parent) {}

AtlasCharacterSheetExporter::~AtlasCharacterSheetExporter() {
  cancel();
  join_worker();
}

void AtlasCharacterSheetExporter::cancel() { cancel_requested_.store(true); }

void AtlasCharacterSheetExporter::join_worker() {
  if (worker_.joinable()) worker_.join();
  running_.store(false);
}

void AtlasCharacterSheetExporter::start_export(CharacterSheetExportSnapshot snap,
                                               CharacterSheetSpec spec,
                                               std::filesystem::path target_path,
                                               std::filesystem::path repo_root) {
  cancel();
  join_worker();

  const uint64_t gen = job_gen_.fetch_add(1) + 1;
  cancel_requested_.store(false);
  running_.store(true);

  QPointer<AtlasCharacterSheetExporter> self(this);
  worker_ = std::thread([self, gen, snap = std::move(snap), spec = std::move(spec),
                         target_path = std::move(target_path),
                         repo_root = std::move(repo_root)]() mutable {
    auto emit_progress = [&](int pct, const QString& stage) {
      if (!self || self->job_gen_.load() != gen) return;
      QMetaObject::invokeMethod(
          self,
          [self, gen, pct, stage]() {
            if (self && self->job_gen_.load() == gen) emit self->progress_changed(pct, stage);
          },
          Qt::QueuedConnection);
    };
    auto emit_done = [&](bool ok, const QString& saved, const QString& err) {
      if (!self || self->job_gen_.load() != gen) return;
      self->running_.store(false);
      QMetaObject::invokeMethod(
          self,
          [self, gen, ok, saved, err]() {
            if (self && self->job_gen_.load() == gen) emit self->finished(ok, saved, err);
          },
          Qt::QueuedConnection);
    };

    // Validate output path strictly outside repo BEFORE rendering (reusing #297 guard).
    std::string path_err;
    if (!rp::dashboard::atlas_tiles::validate_poster_export_path(target_path, repo_root,
                                                                 &path_err)) {
      emit_done(false, {}, QString::fromStdString(path_err));
      return;
    }

    QString render_err;
    const QImage img = render_character_sheet_image(
        snap, spec, &render_err,
        [&](int pct, const QString& st) { emit_progress((pct * 90) / 100, st); },
        self ? &self->cancel_requested_ : nullptr);
    if (img.isNull()) {
      emit_done(false, {}, render_err.isEmpty() ? QStringLiteral("Render failed.") : render_err);
      return;
    }
    if (self && self->cancel_requested_.load()) {
      emit_done(false, {}, QStringLiteral("Export cancelled."));
      return;
    }

    emit_progress(95, QStringLiteral("Writing PNG file…"));
    QString save_err;
    if (!rp::dashboard::atlas_tiles::save_poster_png(img, target_path, repo_root, &save_err)) {
      emit_done(false, {}, save_err);
      return;
    }

    emit_progress(100, QStringLiteral("Saved character sheet PNG."));
    emit_done(true, QString::fromStdString(target_path.string()), {});
  });
}

// ---------------------------------------------------------------------------
// Velvet "Export character sheet…" Dialog
// ---------------------------------------------------------------------------

AtlasCharacterSheetExportDialog::AtlasCharacterSheetExportDialog(
    CharacterSheetExportSnapshot snap,
    std::filesystem::path repo_root,
    std::filesystem::path data_root,
    QWidget* parent)
    : QDialog(parent),
      snap_(std::move(snap)),
      repo_root_(std::move(repo_root)),
      data_root_(std::move(data_root)),
      date_iso_(atlas::today().toString(Qt::ISODate)) {
  setWindowTitle(QStringLiteral("Export Character Sheet — %1")
                     .arg(QString::fromStdString(snap_.data.name)));
  setMinimumWidth(520);
  atlas::set_style(this,
      "QDialog { background: @surface_alt; color: @text; }"
      "QGroupBox { border: 1px solid @border; border-radius: @radius_md; margin-top: @space_lg; "
      "padding: @space_xl @space_lg @space_lg @space_lg; font-weight: bold; color: @accent; }"
      "QGroupBox::title { subcontrol-origin: margin; left: 10px; padding: 0 @space_xs; }"
      "QLabel { background: transparent; color: @text; }"
      "QLineEdit { background: @surface; color: @text; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: @space_xs @space_md; font-family: monospace; font-size: @fs_small; }"
      "QRadioButton, QCheckBox { background: transparent; color: @text; spacing: 6px; }"
      "QProgressBar { background: @surface; border: 1px solid @border; border-radius: @radius_sm; "
      "text-align: center; color: @text; height: 18px; }"
      "QProgressBar::chunk { background: @accent; border-radius: @radius_xs; }"
      "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
      "border-radius: @radius_sm; padding: @space_sm @space_xl; font-weight: bold; }"
      "QPushButton:hover { border-color: @accent; }"
      "QPushButton:disabled { opacity: 0.45; }");

  exporter_ = new AtlasCharacterSheetExporter(this);
  connect(exporter_, &AtlasCharacterSheetExporter::progress_changed, this,
          [this](int pct, const QString& stage) {
            if (progress_bar_) progress_bar_->setValue(pct);
            if (status_label_) status_label_->setText(stage);
          });
  connect(exporter_, &AtlasCharacterSheetExporter::finished, this,
          [this](bool ok, const QString& saved_path, const QString& error) {
            set_controls_enabled(true);
            if (ok) {
              last_saved_path_ = saved_path;
              if (progress_bar_) progress_bar_->setValue(100);
              if (status_label_) {
                atlas::set_style(status_label_, "color: @ok; font-weight: bold;");
                status_label_->setText(QStringLiteral("Saved: %1").arg(saved_path));
              }
            } else {
              if (status_label_) {
                atlas::set_style(status_label_, "color: @error; font-weight: bold;");
                status_label_->setText(error.isEmpty() ? QStringLiteral("Export failed.") : error);
              }
            }
            emit export_finished(ok, saved_path, error);
          });

  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_lg", {"space_xxl", "space_xl"});

  // Card summary header.
  auto* hdr = new QLabel(
      QStringLiteral("<b>%1</b> · %2 · Confidence: %3 · %4")
          .arg(QString::fromStdString(snap_.data.name),
               QString::fromStdString(snap_.data.kind_label),
               QString::fromStdString(snap_.data.confidence),
               QString::fromStdString(snap_.data.open_questions_summary)),
      this);
  hdr->setWordWrap(true);
  root->addWidget(hdr);

  // Scale & Safe Share group.
  auto* opts_box = new QGroupBox(QStringLiteral("Card Options"), this);
  auto* opts_lay = new QVBoxLayout(opts_box);
  ui::theme_gaps(opts_box, opts_lay, "space_md");

  auto* scale_row = new QHBoxLayout();
  scale_1x_radio_ = new QRadioButton(QStringLiteral("Standard (1× · 1200 px wide)"), opts_box);
  scale_2x_radio_ = new QRadioButton(QStringLiteral("HiDPI Print (2× · 2400 px wide)"), opts_box);
  scale_1x_radio_->setChecked(true);
  connect(scale_1x_radio_, &QRadioButton::toggled, this, [this](bool on) {
    if (on) {
      refresh_default_filename_if_untouched();
      update_preview_labels();
    }
  });
  connect(scale_2x_radio_, &QRadioButton::toggled, this, [this](bool on) {
    if (on) {
      refresh_default_filename_if_untouched();
      update_preview_labels();
    }
  });
  scale_row->addWidget(scale_1x_radio_);
  scale_row->addWidget(scale_2x_radio_);
  scale_row->addStretch(1);
  opts_lay->addLayout(scale_row);

  safe_share_chk_ = new QCheckBox(
      QStringLiteral("Safe Share (mask portraits above T0 / unknown tier — Rule 7)"), opts_box);
  safe_share_chk_->setChecked(snap_.safe_share);
  if (snap_.safe_share) {
    safe_share_chk_->setEnabled(false);
    safe_share_chk_->setToolTip(
        QStringLiteral("Atlas Safe Share is ON; export cannot unmask >T0 portraits."));
  }
  connect(safe_share_chk_, &QCheckBox::toggled, this, [this]() {
    refresh_default_filename_if_untouched();
    update_preview_labels();
  });
  opts_lay->addWidget(safe_share_chk_);

  preview_label_ = new QLabel(opts_box);
  atlas::set_style(preview_label_, "color: @text_secondary; font-size: @fs_caption;");
  preview_label_->setWordWrap(true);
  opts_lay->addWidget(preview_label_);
  root->addWidget(opts_box);

  // Output path group (defaults to $ROGUE_PLAY_DATA/atlas/exports/, never inside repo).
  auto* dest_box = new QGroupBox(QStringLiteral("Destination (outside repository)"), this);
  auto* dest_lay = new QHBoxLayout(dest_box);
  path_edit_ = new QLineEdit(dest_box);
  connect(path_edit_, &QLineEdit::textEdited, this, [this]() { path_user_edited_ = true; });
  dest_lay->addWidget(path_edit_, 1);
  browse_btn_ = new QPushButton(QStringLiteral("Browse…"), dest_box);
  connect(browse_btn_, &QPushButton::clicked, this, &AtlasCharacterSheetExportDialog::on_browse);
  dest_lay->addWidget(browse_btn_);
  root->addWidget(dest_box);

  progress_bar_ = new QProgressBar(this);
  progress_bar_->setRange(0, 100);
  progress_bar_->setValue(0);
  root->addWidget(progress_bar_);

  status_label_ = new QLabel(QStringLiteral("Ready to render off-thread CPU PNG card."), this);
  status_label_->setWordWrap(true);
  atlas::set_style(status_label_, "color: @text_secondary; font-size: @fs_caption;");
  root->addWidget(status_label_);

  auto* btn_row = new QHBoxLayout();
  btn_row->addStretch(1);
  cancel_btn_ = new QPushButton(QStringLiteral("Close"), this);
  connect(cancel_btn_, &QPushButton::clicked, this, [this]() {
    if (exporter_ && exporter_->running()) {
      exporter_->cancel();
    } else {
      reject();
    }
  });
  btn_row->addWidget(cancel_btn_);

  export_btn_ = new QPushButton(QStringLiteral("Export PNG"), this);
  atlas::set_style(export_btn_,
      "QPushButton { background: @accent; color: @accent_text; border: 1px solid @accent; "
      "border-radius: @radius_sm; padding: @space_sm @space_xxl; font-weight: bold; }"
      "QPushButton:hover { background: @button_hover; }");
  connect(export_btn_, &QPushButton::clicked, this,
          &AtlasCharacterSheetExportDialog::start_export_now);
  btn_row->addWidget(export_btn_);
  root->addLayout(btn_row);

  refresh_default_filename_if_untouched();
  update_preview_labels();
}

AtlasCharacterSheetExportDialog::~AtlasCharacterSheetExportDialog() {
  if (exporter_) exporter_->cancel();
}

void AtlasCharacterSheetExportDialog::set_scale(int scale) {
  if (scale >= 2) {
    if (scale_2x_radio_) scale_2x_radio_->setChecked(true);
  } else {
    if (scale_1x_radio_) scale_1x_radio_->setChecked(true);
  }
  refresh_default_filename_if_untouched();
  update_preview_labels();
}

void AtlasCharacterSheetExportDialog::set_safe_share_override(bool safe_share) {
  const bool eff = safe_share || snap_.safe_share;
  if (safe_share_chk_) safe_share_chk_->setChecked(eff);
  refresh_default_filename_if_untouched();
  update_preview_labels();
}

void AtlasCharacterSheetExportDialog::set_output_path(const QString& path) {
  path_user_edited_ = true;
  if (path_edit_) path_edit_->setText(path);
}

QString AtlasCharacterSheetExportDialog::output_path() const {
  return path_edit_ ? path_edit_->text().trimmed() : QString();
}

int AtlasCharacterSheetExportDialog::progress_value() const {
  return progress_bar_ ? progress_bar_->value() : 0;
}

QString AtlasCharacterSheetExportDialog::status_text() const {
  return status_label_ ? status_label_->text() : QString();
}

CharacterSheetSpec AtlasCharacterSheetExportDialog::build_spec() const {
  CharacterSheetSpec spec;
  spec.scale = (scale_2x_radio_ && scale_2x_radio_->isChecked()) ? 2 : 1;
  spec.safe_share = snap_.safe_share || (safe_share_chk_ && safe_share_chk_->isChecked());
  spec.show_mechanics = snap_.show_mechanics;
  spec.date_iso = date_iso_.toStdString();
  return spec;
}

void AtlasCharacterSheetExportDialog::refresh_default_filename_if_untouched() {
  if (path_user_edited_ || !path_edit_) return;
  const CharacterSheetSpec spec = build_spec();
  const auto dir = rp::dashboard::atlas_tiles::default_poster_export_dir(data_root_);
  const std::string fname =
      default_character_sheet_filename(snap_.data.id, spec.date_iso, spec.scale, spec.safe_share);
  path_edit_->setText(QString::fromStdString((dir / fname).string()));
}

void AtlasCharacterSheetExportDialog::update_preview_labels() {
  if (!preview_label_) return;
  const CharacterSheetSpec spec = build_spec();
  const auto [w, h] = compute_character_sheet_dimensions(snap_.data, spec.scale);
  const QString portrait_note =
      (portrait_visual_state(snap_.data.portrait, spec.safe_share) ==
       PortraitVisualState::SafeMasked)
          ? QStringLiteral("Portrait masked (T0 MASK)")
          : (snap_.data.portrait_state == PortraitVisualState::Missing
                 ? QStringLiteral("Portrait placeholder ('?' monogram)")
                 : QStringLiteral("Portrait included (%1)")
                       .arg(QString::fromStdString(snap_.data.portrait_tier_badge)));
  preview_label_->setText(QStringLiteral("Output: %1×%2 PNG · %3 · %4 §7 links · INTERNAL ONLY bar")
                              .arg(w)
                              .arg(h)
                              .arg(portrait_note, QString::number(snap_.data.relationships.size())));
}

void AtlasCharacterSheetExportDialog::set_controls_enabled(bool enabled) {
  if (scale_1x_radio_) scale_1x_radio_->setEnabled(enabled);
  if (scale_2x_radio_) scale_2x_radio_->setEnabled(enabled);
  if (safe_share_chk_) safe_share_chk_->setEnabled(enabled && !snap_.safe_share);
  if (path_edit_) path_edit_->setEnabled(enabled);
  if (browse_btn_) browse_btn_->setEnabled(enabled);
  if (export_btn_) export_btn_->setEnabled(enabled);
  if (cancel_btn_) cancel_btn_->setText(enabled ? QStringLiteral("Close") : QStringLiteral("Cancel"));
}

void AtlasCharacterSheetExportDialog::on_browse() {
  const QString current = output_path();
  const QString chosen = QFileDialog::getSaveFileName(
      this, QStringLiteral("Export Character Sheet PNG"), current,
      QStringLiteral("PNG Images (*.png)"));
  if (!chosen.isEmpty()) {
    set_output_path(chosen.endsWith(QStringLiteral(".png"), Qt::CaseInsensitive)
                        ? chosen
                        : (chosen + QStringLiteral(".png")));
  }
}

void AtlasCharacterSheetExportDialog::start_export_now() {
  if (!exporter_ || exporter_->running()) return;
  const QString dest = output_path();
  if (dest.isEmpty()) {
    if (status_label_) status_label_->setText(QStringLiteral("Please choose an output PNG path."));
    return;
  }
  set_controls_enabled(false);
  if (progress_bar_) progress_bar_->setValue(5);
  if (status_label_) {
    atlas::set_style(status_label_, "color: @text_secondary;");
    status_label_->setText(QStringLiteral("Starting off-thread PNG render…"));
  }
  exporter_->start_export(snap_, build_spec(), std::filesystem::path(dest.toStdString()),
                          repo_root_);
}

}  // namespace rp::dashboard::atlas_shell
