#include "time_log_screen.hpp"

#include <QDate>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QUrl>
#include <QUrlQuery>

#include "core/json/json_lite.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::time_log {

TimeLogWidget::TimeLogWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void TimeLogWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  disclaimer_ = new QLabel(
      "Cross enters these minutes. Agents do not invent or auto-fill this log.", this);
  disclaimer_->setWordWrap(true);
  disclaimer_->setObjectName(QStringLiteral("timeLogDisclaimer"));
  layout->addWidget(disclaimer_);

  error_label_ = new QLabel(this);
  error_label_->setObjectName(QStringLiteral("timeLogError"));
  layout->addWidget(error_label_);

  auto* form = new QHBoxLayout();
  date_edit_ = new QLineEdit(QDate::currentDate().toString(Qt::ISODate), this);
  date_edit_->setObjectName(QStringLiteral("timeLogDate"));
  date_edit_->setPlaceholderText(QStringLiteral("YYYY-MM-DD"));
  hand_edit_ = new QLineEdit(this);
  hand_edit_->setObjectName(QStringLiteral("timeLogHand"));
  hand_edit_->setPlaceholderText(QStringLiteral("hand minutes"));
  delegated_edit_ = new QLineEdit(this);
  delegated_edit_->setObjectName(QStringLiteral("timeLogDelegated"));
  delegated_edit_->setPlaceholderText(QStringLiteral("delegated minutes"));
  note_edit_ = new QLineEdit(this);
  note_edit_->setObjectName(QStringLiteral("timeLogNote"));
  note_edit_->setPlaceholderText(QStringLiteral("optional note"));
  form->addWidget(new QLabel("Date", this));
  form->addWidget(date_edit_);
  form->addWidget(new QLabel("Hand", this));
  form->addWidget(hand_edit_);
  form->addWidget(new QLabel("Delegated", this));
  form->addWidget(delegated_edit_);
  form->addWidget(note_edit_);
  layout->addLayout(form);

  auto* actions = new QHBoxLayout();
  auto* save_btn = new QPushButton("Record day", this);
  save_btn->setObjectName(QStringLiteral("timeLogSave"));
  auto* clear_btn = new QPushButton("Clear day", this);
  clear_btn->setObjectName(QStringLiteral("timeLogClear"));
  auto* reload_btn = new QPushButton("Reload", this);
  actions->addWidget(save_btn);
  actions->addWidget(clear_btn);
  actions->addWidget(reload_btn);
  actions->addStretch();
  layout->addLayout(actions);

  status_label_ = new QLabel(this);
  status_label_->setObjectName(QStringLiteral("timeLogStatus"));
  layout->addWidget(status_label_);
  totals_label_ = new QLabel(this);
  totals_label_->setObjectName(QStringLiteral("timeLogTotals"));
  layout->addWidget(totals_label_);

  days_table_ = new QTableWidget(0, 4, this);
  days_table_->setObjectName(QStringLiteral("timeLogTable"));
  days_table_->setHorizontalHeaderLabels({"Date", "Hand", "Delegated", "Note"});
  days_table_->horizontalHeader()->setStretchLastSection(true);
  layout->addWidget(days_table_);

  connect(save_btn, &QPushButton::clicked, this, [this] { save_day(); });
  connect(clear_btn, &QPushButton::clicked, this, [this] { clear_day(); });
  connect(reload_btn, &QPushButton::clicked, this, [this] { reload(); });
  connect(date_edit_, &QLineEdit::editingFinished, this, [this] { reload(); });
}

void TimeLogWidget::set_api(ApiClient* api) { api_ = api; }

void TimeLogWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const QString date = date_edit_->text().trimmed();
  QUrlQuery query;
  if (!date.isEmpty()) query.addQueryItem(QStringLiteral("date"), date);
  QString path = QStringLiteral("/time-log");
  if (!query.isEmpty()) path += QLatin1Char('?') + query.toString(QUrl::FullyEncoded);
  status_strip_->set_loading(QStringLiteral("Loading time log…"));
  ++in_flight_;
  api_->get_json(path, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      in_flight_ = 0;
      status_strip_->set_error(resp.error.isEmpty()
                                   ? QStringLiteral("Cannot reach the control server")
                                   : resp.error);
      error_label_->setText("time log failed: " + resp.error);
      return;
    }
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      error_label_->setText("time log: invalid JSON");
      return;
    }
    TimeLogReport report;
    if (!parse_report(root, report)) {
      error_label_->setText("time log: unexpected shape");
      return;
    }
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    set_report(report);
  });
#endif
}

void TimeLogWidget::set_report(const TimeLogReport& report) {
  report_ = report;
  loaded_ = true;
  render();
}

void TimeLogWidget::show_day(const DayRecord& day) {
  report_.day = day;
  loaded_ = true;
  render();
}

void TimeLogWidget::render() {
  if (!loaded_) return;
  if (!report_.disclaimer.empty()) {
    disclaimer_->setText(QString::fromStdString(report_.disclaimer));
  }
  if (!report_.day.date.empty() && date_edit_->text().trimmed().isEmpty()) {
    date_edit_->setText(QString::fromStdString(report_.day.date));
  }
  if (report_.day.recorded && report_.day.hand_minutes && report_.day.delegated_minutes) {
    hand_edit_->setText(QString::number(*report_.day.hand_minutes));
    delegated_edit_->setText(QString::number(*report_.day.delegated_minutes));
    note_edit_->setText(QString::fromStdString(report_.day.note));
  } else {
    hand_edit_->clear();
    delegated_edit_->clear();
    note_edit_->clear();
  }
  status_label_->setText(QString::fromStdString(format_day_status(report_.day)));
  totals_label_->setText(
      QStringLiteral("Recorded days: %1 · hand %2 · delegated %3")
          .arg(report_.recorded_days)
          .arg(report_.hand_minutes)
          .arg(report_.delegated_minutes));
  days_table_->setRowCount(static_cast<int>(report_.days.size()));
  for (int i = 0; i < static_cast<int>(report_.days.size()); ++i) {
    const auto& row = report_.days[i];
    days_table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(row.date)));
    days_table_->setItem(
        i, 1, new QTableWidgetItem(row.hand_minutes ? QString::number(*row.hand_minutes)
                                                    : QString()));
    days_table_->setItem(
        i, 2,
        new QTableWidgetItem(row.delegated_minutes ? QString::number(*row.delegated_minutes)
                                                   : QString()));
    days_table_->setItem(i, 3, new QTableWidgetItem(QString::fromStdString(row.note)));
  }
}

void TimeLogWidget::save_day() {
  const auto hand = parse_minutes_field(hand_edit_->text().toStdString());
  const auto delegated = parse_minutes_field(delegated_edit_->text().toStdString());
  if (!hand || !delegated) {
    error_label_->setText("Enter both hand and delegated minutes. Leave the day blank to keep it empty.");
    return;
  }
  error_label_->clear();
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  const auto payload = build_save_payload(date_edit_->text().trimmed().toStdString(), *hand,
                                          *delegated, note_edit_->text().toStdString());
  const QJsonObject obj =
      QJsonDocument::fromJson(QString::fromStdString(json_lite::dump(payload)).toUtf8()).object();
  api_->put_json("/time-log", obj, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      error_label_->setText("save failed: " + resp.error);
      return;
    }
    reload();
  });
#else
  DayRecord day;
  day.date = date_edit_->text().trimmed().toStdString();
  day.recorded = true;
  day.hand_minutes = *hand;
  day.delegated_minutes = *delegated;
  day.note = note_edit_->text().toStdString();
  show_day(day);
#endif
}

void TimeLogWidget::clear_day() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  QUrlQuery query;
  query.addQueryItem(QStringLiteral("date"), date_edit_->text().trimmed());
  const QString path =
      QStringLiteral("/time-log?") + query.toString(QUrl::FullyEncoded);
  api_->delete_json(path, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      error_label_->setText("clear failed: " + resp.error);
      return;
    }
    reload();
  });
#else
  DayRecord day;
  day.date = date_edit_->text().trimmed().toStdString();
  day.recorded = false;
  show_day(day);
#endif
}

TimeLogScreen::TimeLogScreen(QWidget* parent) { widget_ = new TimeLogWidget(parent); }

rp::dashboard::ScreenDescriptor TimeLogScreen::descriptor() const {
  return {"time-log", "Time Log", "Command & Telemetry",
          "Daily minutes worked by hand versus delegated; Cross enters the numbers"};
}

void TimeLogScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void TimeLogScreen::on_activated(const rp::dashboard::NavigationRequest&) { widget_->reload(); }

}  // namespace rp::dashboard::time_log
