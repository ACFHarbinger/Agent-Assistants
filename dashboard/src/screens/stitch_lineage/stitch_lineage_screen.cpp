#include "stitch_lineage_screen.hpp"

#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QStringList>
#include <QUrl>
#include <QUrlQuery>

#include "core/json/json_lite.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::stitch_lineage {

StitchLineageWidget::StitchLineageWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void StitchLineageWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  notice_ = new QLabel(
      QStringLiteral("Read-only stitch lineage. This view lists edit history and output "
                     "records. It never writes an edit."),
      this);
  notice_->setObjectName(QStringLiteral("stitchLineageNotice"));
  notice_->setWordWrap(true);
  layout->addWidget(notice_);

  error_label_ = new QLabel(this);
  error_label_->setObjectName(QStringLiteral("stitchLineageError"));
  layout->addWidget(error_label_);

  missing_label_ = new QLabel(this);
  missing_label_->setObjectName(QStringLiteral("stitchLineageMissing"));
  missing_label_->setWordWrap(true);
  layout->addWidget(missing_label_);

  auto* pick = new QHBoxLayout();
  output_combo_ = new QComboBox(this);
  output_combo_->setObjectName(QStringLiteral("stitchLineageOutputs"));
  path_edit_ = new QLineEdit(this);
  path_edit_->setObjectName(QStringLiteral("stitchLineagePath"));
  path_edit_->setPlaceholderText(QStringLiteral("stitched .png output path"));
  auto* load_btn = new QPushButton(QStringLiteral("Load lineage"), this);
  load_btn->setObjectName(QStringLiteral("stitchLineageLoad"));
  connect(load_btn, &QPushButton::clicked, this, [this] { load_path(path_edit_->text()); });
  connect(output_combo_, &QComboBox::currentIndexChanged, this, [this](int index) {
    if (index < 0) return;
    const QString path = output_combo_->itemData(index).toString();
    if (path.isEmpty()) return;
    path_edit_->setText(path);
    load_path(path);
  });
  pick->addWidget(output_combo_, 1);
  pick->addWidget(path_edit_, 2);
  pick->addWidget(load_btn);
  layout->addLayout(pick);

  auto* reload_btn = new QPushButton(QStringLiteral("Reload outputs"), this);
  reload_btn->setObjectName(QStringLiteral("stitchLineageReload"));
  connect(reload_btn, &QPushButton::clicked, this, [this] { reload(); });
  layout->addWidget(reload_btn);

  lineage_summary_ = new QLabel(this);
  lineage_summary_->setObjectName(QStringLiteral("stitchLineageSummary"));
  lineage_summary_->setWordWrap(true);
  layout->addWidget(lineage_summary_);

  history_table_ = new QTableWidget(0, 6, this);
  history_table_->setObjectName(QStringLiteral("stitchLineageHistory"));
  history_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Seq"), QStringLiteral("Kind"), QStringLiteral("Reviewer"),
       QStringLiteral("Reason"), QStringLiteral("Time"), QStringLiteral("Status")});
  history_table_->horizontalHeader()->setStretchLastSection(true);
  layout->addWidget(history_table_);

  frames_table_ = new QTableWidget(0, 4, this);
  frames_table_->setObjectName(QStringLiteral("stitchLineageFrames"));
  frames_table_->setHorizontalHeaderLabels({QStringLiteral("Index"), QStringLiteral("Path"),
                                            QStringLiteral("SHA-256"), QStringLiteral("t_ms")});
  frames_table_->horizontalHeader()->setStretchLastSection(true);
  layout->addWidget(frames_table_);
}

void StitchLineageWidget::set_api(ApiClient* api) { api_ = api; }

void StitchLineageWidget::apply_reply(const std::string& json, const char* fail_prefix) {
  rp::dashboard::json_lite::Value root;
  if (!rp::dashboard::json_lite::parse(json, root)) {
    error_label_->setText(QString::fromUtf8(fail_prefix) + QStringLiteral(": invalid JSON"));
    return;
  }
  Store store;
  if (!parse_store(root, store)) {
    error_label_->setText(QString::fromUtf8(fail_prefix) + QStringLiteral(": unexpected shape"));
    return;
  }
  error_label_->clear();
  set_store(store);
}

void StitchLineageWidget::request(const QString& api_path) {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Loading stitch lineage…"));
  ++in_flight_;
  api_->get_json(api_path, [this](const ApiResponse& resp) {
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    if (!resp.ok) {
      status_strip_->set_error(resp.error.isEmpty()
                                   ? QStringLiteral("Cannot reach the control server")
                                   : resp.error);
      error_label_->setText(QStringLiteral("stitch lineage failed: ") + resp.error);
      return;
    }
    apply_reply(resp.json.toJson(QJsonDocument::Compact).toStdString(), "stitch lineage");
  });
#else
  (void)api_path;
#endif
}

void StitchLineageWidget::reload() { request(QStringLiteral("/stitch-lineage/outputs")); }

void StitchLineageWidget::load_path(const QString& path) {
  const QString trimmed = path.trimmed();
  if (trimmed.isEmpty()) {
    reload();
    return;
  }
  QUrl url(QStringLiteral("/stitch-lineage"));
  QUrlQuery query;
  query.addQueryItem(QStringLiteral("path"), trimmed);
  url.setQuery(query);
  request(url.toString());
}

void StitchLineageWidget::set_store(const Store& store) {
  store_ = store;
  loaded_ = true;
  render();
}

void StitchLineageWidget::render() {
  if (!loaded_) return;
  if (!store_.notice.empty()) notice_->setText(QString::fromStdString(store_.notice));

  if (!store_.outputs.empty()) {
    const QString keep = path_edit_->text();
    output_combo_->blockSignals(true);
    output_combo_->clear();
    output_combo_->addItem(QStringLiteral("Choose an output"), QString());
    for (const auto& row : store_.outputs) {
      QString label = QString::fromStdString(row.name.empty() ? row.output_path : row.name);
      if (row.output_missing) label += QStringLiteral(" (output missing)");
      output_combo_->addItem(label, QString::fromStdString(row.output_path));
    }
    output_combo_->blockSignals(false);
    if (!keep.isEmpty()) path_edit_->setText(keep);
  }

  QStringList missing;
  if (store_.missing_output) missing << QStringLiteral("output file missing");
  if (store_.missing_history) missing << QStringLiteral("edit history missing");
  if (store_.missing_lineage) missing << QStringLiteral("lineage record missing");
  if (store_.history_truncated) missing << QStringLiteral("history file truncated");
  if (!store_.history_error.empty()) missing << QString::fromStdString(store_.history_error);
  if (!store_.lineage_error.empty()) missing << QString::fromStdString(store_.lineage_error);
  missing_label_->setText(missing.join(QStringLiteral(" · ")));

  history_table_->setRowCount(static_cast<int>(store_.history.size()));
  for (int i = 0; i < static_cast<int>(store_.history.size()); ++i) {
    const auto& row = store_.history[i];
    history_table_->setItem(i, 0, new QTableWidgetItem(QString::number(row.seq)));
    history_table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(row.kind)));
    history_table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(row.reviewer)));
    history_table_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(row.reason)));
    history_table_->setItem(i, 4, new QTableWidgetItem(QString::fromStdString(row.time)));
    history_table_->setItem(i, 5, new QTableWidgetItem(QString::fromStdString(row.status)));
  }

  frames_table_->setRowCount(static_cast<int>(store_.lineage.frames.size()));
  for (int i = 0; i < static_cast<int>(store_.lineage.frames.size()); ++i) {
    const auto& row = store_.lineage.frames[i];
    frames_table_->setItem(i, 0, new QTableWidgetItem(QString::number(row.index)));
    frames_table_->setItem(i, 1, new QTableWidgetItem(QString::fromStdString(row.path)));
    frames_table_->setItem(i, 2, new QTableWidgetItem(QString::fromStdString(row.sha256)));
    frames_table_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(row.t_ms)));
  }

  if (store_.has_lineage) {
    QString summary = QStringLiteral("source %1 · review %2 · time %3–%4 ms · snapshot %5")
                          .arg(QString::fromStdString(store_.lineage.source_digest),
                               QString::fromStdString(store_.lineage.review_state),
                               QString::fromStdString(store_.lineage.start_ms),
                               QString::fromStdString(store_.lineage.end_ms),
                               QString::fromStdString(store_.lineage.snapshot_id));
    if (store_.has_lineage_verified) {
      summary += store_.lineage_verified ? QStringLiteral(" · digests verified")
                                         : QStringLiteral(" · digest check failed");
    }
    if (!store_.lineage_verify_error.empty()) {
      summary += QStringLiteral(" · ") + QString::fromStdString(store_.lineage_verify_error);
    }
    lineage_summary_->setText(summary);
  } else if (!store_.output_path.empty()) {
    lineage_summary_->setText(QStringLiteral("No lineage record for this output."));
  } else {
    lineage_summary_->clear();
  }
}

StitchLineageScreen::StitchLineageScreen(QWidget* parent) {
  widget_ = new StitchLineageWidget(parent);
}

rp::dashboard::ScreenDescriptor StitchLineageScreen::descriptor() const {
  return {"stitch_lineage", "Stitch Lineage", "Dataset & Models",
          "Read-only stitch edit history and output lineage"};
}

void StitchLineageScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void StitchLineageScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  const auto it = request.params.find("path");
  if (it != request.params.end() && !it->second.empty()) {
    widget_->path_edit()->setText(QString::fromStdString(it->second));
    widget_->load_path(QString::fromStdString(it->second));
    return;
  }
  widget_->reload();
}

}  // namespace rp::dashboard::stitch_lineage
