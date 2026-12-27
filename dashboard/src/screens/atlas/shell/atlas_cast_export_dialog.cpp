#include "screens/atlas/common/atlas_style.hpp"
#include "screens/atlas/shell/atlas_cast_export.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDate>
#include <QDir>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QMetaObject>
#include <QPainter>
#include <QPainterPath>
#include <QPen>
#include <QPointer>
#include <QProgressBar>
#include <QPushButton>
#include <QRadialGradient>
#include <QRadioButton>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <system_error>
#include <utility>

#include "screens/atlas/common/atlas_today.hpp"
#include "screens/atlas/tiles/atlas_poster_export.hpp"

namespace rp::dashboard::atlas_shell {

AtlasCastExportDialog::AtlasCastExportDialog(CountProvider count_provider,
                                             SnapshotProvider snapshot_provider,
                                             bool atlas_safe_share,
                                             bool show_mechanics,
                                             std::filesystem::path repo_root,
                                             std::filesystem::path data_root,
                                             QWidget* parent)
    : QDialog(parent),
      count_provider_(std::move(count_provider)),
      snapshot_provider_(std::move(snapshot_provider)),
      atlas_safe_share_(atlas_safe_share),
      show_mechanics_(show_mechanics),
      repo_root_(std::move(repo_root)),
      data_root_(std::move(data_root)),
      date_iso_(atlas::today().toString(Qt::ISODate)),
      exporter_(new AtlasCastExporter(this)) {
  setWindowTitle(QStringLiteral("Export Cast Sheets & Contact Sheet"));
  setMinimumWidth(640);
  atlas::set_style(this,
      "QDialog { background: @surface_alt; color: @text; }"
      "QGroupBox { color: @accent; font-weight: bold; border: 1px solid @border; "
      "border-radius: @radius_md; margin-top: @space_lg; padding: @space_lg; }"
      "QGroupBox::title { subcontrol-origin: margin; left: 12px; padding: 0 @space_sm; }"
      "QLabel { color: @text; }"
      "QComboBox, QLineEdit { background: @surface; color: @text; border: 1px solid @border; "
      "border-radius: @radius_sm; padding: @space_xs @space_md; }"
      "QComboBox:focus, QLineEdit:focus { border-color: @accent; }"
      "QRadioButton, QCheckBox { color: @text; spacing: 6px; }"
      "QProgressBar { background: @surface; border: 1px solid @border; border-radius: @radius_sm; "
      "text-align: center; color: @text; height: 20px; }"
      "QProgressBar::chunk { background: @accent; border-radius: @radius_sm; }"
      "QPushButton { background: @button_bg; color: @text; border: 1px solid @button_border; "
      "border-radius: @radius_md; padding: @space_sm @space_xl; font-weight: bold; }"
      "QPushButton:hover { border-color: @accent; color: @accent; }"
      "QPushButton:disabled { color: @disabled_text; border-color: @button_border; }"
      "QPushButton#primaryExportBtn { background: @button_bg; color: @accent; "
      "border: 1px solid @accent; }"
      "QPushButton#primaryExportBtn:hover { background: @button_hover; }");

  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_lg", {"space_xxl", "space_xl"});

  auto* subtitle = new QLabel(
      QStringLiteral("Exports one character sheet PNG per matched cast member plus one contact "
                     "sheet PNG into a dated folder outside the repository."),
      this);
  subtitle->setWordWrap(true);
  atlas::set_style(subtitle, QStringLiteral("color: @text_secondary; font-size: @fs_small;"));
  root->addWidget(subtitle);

  // Filter group: Kind + Squad.
  auto* filter_box = new QGroupBox(QStringLiteral("Cast Filter"), this);
  auto* filter_row = new QHBoxLayout(filter_box);
  ui::theme_gaps(filter_box, filter_row, "space_lg");

  filter_row->addWidget(new QLabel(QStringLiteral("Kind:"), filter_box));
  kind_combo_ = new QComboBox(filter_box);
  kind_combo_->addItem(QStringLiteral("All kinds"), QStringLiteral(""));
  kind_combo_->addItem(QStringLiteral("Playable"), QStringLiteral("playable"));
  kind_combo_->addItem(QStringLiteral("Boss"), QStringLiteral("boss"));
  kind_combo_->addItem(QStringLiteral("Elite"), QStringLiteral("elite"));
  kind_combo_->addItem(QStringLiteral("Figure"), QStringLiteral("figure"));
  kind_combo_->addItem(QStringLiteral("Anonymous"), QStringLiteral("anonymous"));
  filter_row->addWidget(kind_combo_, 1);

  filter_row->addWidget(new QLabel(QStringLiteral("Squad:"), filter_box));
  squad_combo_ = new QComboBox(filter_box);
  squad_combo_->addItem(QStringLiteral("All squads"), 0);
  squad_combo_->addItem(QStringLiteral("Squad 1"), 1);
  squad_combo_->addItem(QStringLiteral("Squad 2"), 2);
  filter_row->addWidget(squad_combo_, 1);
  root->addWidget(filter_box);

  // Options group: Resolution + Safe Share.
  auto* opt_box = new QGroupBox(QStringLiteral("Render Options"), this);
  auto* opt_col = new QVBoxLayout(opt_box);
  ui::theme_gaps(opt_box, opt_col, "space_md");

  auto* scale_row = new QHBoxLayout();
  scale_1x_radio_ = new QRadioButton(QStringLiteral("1× Standard"), opt_box);
  scale_2x_radio_ = new QRadioButton(QStringLiteral("2× HiDPI"), opt_box);
  scale_1x_radio_->setChecked(true);
  scale_row->addWidget(scale_1x_radio_);
  scale_row->addWidget(scale_2x_radio_);
  scale_row->addStretch(1);
  opt_col->addLayout(scale_row);

  safe_share_chk_ = new QCheckBox(
      QStringLiteral("Safe Share (T0 mask on above-T0 / unknown portraits on sheets and contact sheet)"),
      opt_box);
  safe_share_chk_->setChecked(atlas_safe_share_);
  if (atlas_safe_share_) {
    safe_share_chk_->setEnabled(false);
    safe_share_chk_->setToolTip(
        QStringLiteral("Safe Share is active in the Lore Atlas and cannot be downgraded for export."));
  }
  opt_col->addWidget(safe_share_chk_);
  root->addWidget(opt_box);

  // Destination folder group.
  auto* dir_box = new QGroupBox(QStringLiteral("Destination Folder (outside repository)"), this);
  auto* dir_row = new QHBoxLayout(dir_box);
  dir_edit_ = new QLineEdit(dir_box);
  browse_btn_ = new QPushButton(QStringLiteral("Browse…"), dir_box);
  dir_row->addWidget(dir_edit_, 1);
  dir_row->addWidget(browse_btn_);
  root->addWidget(dir_box);

  // Preview + progress.
  preview_label_ = new QLabel(this);
  preview_label_->setWordWrap(true);
  atlas::set_style(preview_label_, QStringLiteral("color: @accent; font-size: @fs_small; font-weight: bold;"));
  root->addWidget(preview_label_);

  progress_bar_ = new QProgressBar(this);
  progress_bar_->setRange(0, 100);
  progress_bar_->setValue(0);
  root->addWidget(progress_bar_);

  status_label_ = new QLabel(QStringLiteral("Ready to export."), this);
  status_label_->setWordWrap(true);
  atlas::set_style(status_label_, QStringLiteral("color: @text_secondary; font-size: @fs_small;"));
  root->addWidget(status_label_);

  // Buttons.
  auto* btn_row = new QHBoxLayout();
  btn_row->addStretch(1);
  cancel_btn_ = new QPushButton(QStringLiteral("Close"), this);
  export_btn_ = new QPushButton(QStringLiteral("Export Cast"), this);
  export_btn_->setObjectName(QStringLiteral("primaryExportBtn"));
  btn_row->addWidget(cancel_btn_);
  btn_row->addWidget(export_btn_);
  root->addLayout(btn_row);

  // Connections.
  connect(kind_combo_, &QComboBox::currentIndexChanged, this, [this]() {
    refresh_default_dir_if_untouched();
    update_preview_labels();
  });
  connect(squad_combo_, &QComboBox::currentIndexChanged, this, [this]() {
    refresh_default_dir_if_untouched();
    update_preview_labels();
  });
  connect(scale_1x_radio_, &QRadioButton::toggled, this, [this]() { update_preview_labels(); });
  connect(scale_2x_radio_, &QRadioButton::toggled, this, [this]() { update_preview_labels(); });
  connect(safe_share_chk_, &QCheckBox::toggled, this, [this]() {
    refresh_default_dir_if_untouched();
    update_preview_labels();
  });
  connect(dir_edit_, &QLineEdit::textEdited, this, [this]() { dir_user_edited_ = true; });
  connect(browse_btn_, &QPushButton::clicked, this, [this]() { on_browse(); });
  connect(export_btn_, &QPushButton::clicked, this, [this]() { start_export_now(); });
  connect(cancel_btn_, &QPushButton::clicked, this, [this]() {
    if (is_exporting()) {
      cancel_export_now();
    } else {
      reject();
    }
  });

  connect(exporter_, &AtlasCastExporter::progress_changed, this,
          [this](int /*done_steps*/, int /*total_steps*/, int pct, const QString& stage) {
            progress_bar_->setValue(pct);
            status_label_->setText(stage);
          });
  connect(exporter_, &AtlasCastExporter::finished, this, [this](const CastExportResult& res) {
    last_result_ = res;
    set_controls_enabled(true);
    if (res.ok) {
      progress_bar_->setValue(100);
      status_label_->setText(QStringLiteral("Saved %1 character sheets + contact sheet to %2")
                                 .arg(res.sheet_paths.size())
                                 .arg(res.output_dir));
    } else if (res.cancelled) {
      status_label_->setText(res.error.isEmpty() ? QStringLiteral("Cast export cancelled.")
                                                 : res.error);
    } else {
      status_label_->setText(QStringLiteral("Export failed: %1").arg(res.error));
    }
    emit export_finished(res);
  });

  refresh_default_dir_if_untouched();
  update_preview_labels();
}

AtlasCastExportDialog::~AtlasCastExportDialog() {
  if (exporter_) exporter_->cancel();
}

void AtlasCastExportDialog::set_kind_filter(const QString& kind) {
  const QString low = kind.trimmed().toLower();
  const int idx = kind_combo_->findData(low);
  if (idx >= 0) {
    kind_combo_->setCurrentIndex(idx);
  }
}

void AtlasCastExportDialog::set_squad_filter(int squad) {
  const int idx = squad_combo_->findData(squad);
  if (idx >= 0) {
    squad_combo_->setCurrentIndex(idx);
  }
}

void AtlasCastExportDialog::set_scale(int scale) {
  if (scale >= 2) {
    scale_2x_radio_->setChecked(true);
  } else {
    scale_1x_radio_->setChecked(true);
  }
}

void AtlasCastExportDialog::set_safe_share_override(bool safe_share) {
  if (atlas_safe_share_) {
    safe_share_chk_->setChecked(true);
    return;
  }
  safe_share_chk_->setChecked(safe_share);
}

void AtlasCastExportDialog::set_output_dir(const QString& dir_path) {
  dir_user_edited_ = true;
  dir_edit_->setText(dir_path);
}

QString AtlasCastExportDialog::output_dir() const { return dir_edit_->text().trimmed(); }

CastExportFilter AtlasCastExportDialog::current_filter() const {
  CastExportFilter f;
  if (kind_combo_) {
    f.kind = kind_combo_->currentData().toString().toStdString();
  }
  if (squad_combo_) {
    f.squad = squad_combo_->currentData().toInt();
  }
  return f;
}

int AtlasCastExportDialog::progress_value() const { return progress_bar_->value(); }

QString AtlasCastExportDialog::status_text() const { return status_label_->text(); }

CastExportSpec AtlasCastExportDialog::build_spec() const {
  CastExportSpec spec;
  spec.filter = current_filter();
  spec.scale = scale_2x_radio_->isChecked() ? 2 : 1;
  spec.safe_share = atlas_safe_share_ || safe_share_chk_->isChecked();
  spec.show_mechanics = show_mechanics_;
  spec.date_iso = date_iso_.toStdString();
  return spec;
}

void AtlasCastExportDialog::refresh_default_dir_if_untouched() {
  if (dir_user_edited_) return;
  const CastExportSpec spec = build_spec();
  const auto def_dir =
      default_cast_export_dir(data_root_, spec.date_iso, spec.filter, spec.safe_share);
  dir_edit_->setText(QString::fromStdString(def_dir.string()));
}

void AtlasCastExportDialog::update_preview_labels() {
  const CastExportSpec spec = build_spec();
  matched_count_ = count_provider_ ? count_provider_(spec.filter) : 0;
  const ContactSheetLayout layout = compute_contact_sheet_layout(matched_count_, 0, spec.scale);
  if (matched_count_ <= 0) {
    preview_label_->setText(QStringLiteral("0 characters matched this filter."));
    export_btn_->setEnabled(!is_exporting() && false);
    return;
  }
  const QString safe_note =
      spec.safe_share ? QStringLiteral(" · Safe Share T0 MASK ON") : QString();
  preview_label_->setText(
      QStringLiteral("%1 character%2 matched → %1 sheet PNG%2 + 1 contact sheet (%3×%4 px, %5×%6 grid)%7")
          .arg(matched_count_)
          .arg(QString(matched_count_ == 1 ? "" : "s"), QString::number(layout.out_w),
               QString::number(layout.out_h), QString::number(layout.columns),
               QString::number(layout.rows), safe_note));
  if (!is_exporting()) {
    export_btn_->setEnabled(true);
  }
}

void AtlasCastExportDialog::set_controls_enabled(bool enabled) {
  kind_combo_->setEnabled(enabled);
  squad_combo_->setEnabled(enabled);
  scale_1x_radio_->setEnabled(enabled);
  scale_2x_radio_->setEnabled(enabled);
  safe_share_chk_->setEnabled(enabled && !atlas_safe_share_);
  dir_edit_->setEnabled(enabled);
  browse_btn_->setEnabled(enabled);
  export_btn_->setEnabled(enabled && matched_count_ > 0);
  cancel_btn_->setText(enabled ? QStringLiteral("Close") : QStringLiteral("Cancel Export"));
}

void AtlasCastExportDialog::on_browse() {
  const QString start_dir = dir_edit_->text().trimmed().isEmpty()
                                ? QDir::homePath()
                                : dir_edit_->text().trimmed();
  const QString chosen = QFileDialog::getExistingDirectory(
      this, QStringLiteral("Choose Cast Export Folder"), start_dir);
  if (!chosen.isEmpty()) {
    set_output_dir(chosen);
  }
}

void AtlasCastExportDialog::start_export_now() {
  if (is_exporting()) return;
  const CastExportSpec spec = build_spec();
  const std::filesystem::path target_dir = dir_edit_->text().trimmed().toStdString();
  std::string dir_err;
  if (!validate_cast_export_dir(target_dir, repo_root_, &dir_err)) {
    last_result_ = CastExportResult{};
    last_result_.ok = false;
    last_result_.output_dir = dir_edit_->text().trimmed();
    last_result_.error = QString::fromStdString(dir_err);
    status_label_->setText(QStringLiteral("Export blocked: %1").arg(last_result_.error));
    emit export_finished(last_result_);
    return;
  }

  std::vector<CharacterSheetExportSnapshot> snaps;
  if (snapshot_provider_) {
    snaps = snapshot_provider_(spec.filter, spec.safe_share);
  }
  if (snaps.empty()) {
    last_result_ = CastExportResult{};
    last_result_.ok = false;
    last_result_.output_dir = dir_edit_->text().trimmed();
    last_result_.error = QStringLiteral("No characters matched the selected cast filter.");
    status_label_->setText(last_result_.error);
    emit export_finished(last_result_);
    return;
  }

  progress_bar_->setValue(0);
  status_label_->setText(
      QStringLiteral("Starting cast export (%1 characters)…").arg(snaps.size()));
  set_controls_enabled(false);
  exporter_->start_export(std::move(snaps), spec, target_dir, repo_root_);
}

void AtlasCastExportDialog::cancel_export_now() {
  if (!is_exporting()) return;
  status_label_->setText(QStringLiteral("Cancelling cast export…"));
  exporter_->cancel();
}

}  // namespace rp::dashboard::atlas_shell
