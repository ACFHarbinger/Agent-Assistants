#include "app/main_window.hpp"
#include "ui/charts/run_curves.hpp"

#include <QApplication>
#include <QStyle>
#include <QDialog>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QPlainTextEdit>
#include <QSystemTrayIcon>
#include <QUrl>

namespace rp::dashboard {

void MainWindow::record_notifications(const std::vector<JobNotification>& notes) {
  for (const auto& note : notes) {
    if (recent_jobs_.size() == 100) recent_jobs_.erase(recent_jobs_.begin());
    recent_jobs_.push_back(note);
  }
  auto summary = notes.back();
  if (notes.size() > 1)
    summary.title = std::to_string(notes.size()) + " jobs ended · " + summary.title;
  push_notification(summary);
  if (!isVisible() || isActiveWindow()) return;
  if (!outside_batch_) {
    outside_batch_ = new QTimer(this);
    outside_batch_->setSingleShot(true);
    connect(outside_batch_, &QTimer::timeout, this, [this] {
      const auto count = outside_count_;
      outside_count_ = 0;
      if (isActiveWindow() || !count) return;
      if (QSystemTrayIcon::isSystemTrayAvailable() && QSystemTrayIcon::supportsMessages()) {
        auto* tray = new QSystemTrayIcon(style()->standardIcon(QStyle::SP_MessageBoxInformation), this);
        tray->show();
        tray->showMessage(tr("Dashboard"), tr("%1 jobs ended. Open Jobs for details.").arg(count));
        QTimer::singleShot(10000, tray, &QObject::deleteLater);
      } else {
        QApplication::alert(this, 5000);
      }
    });
  }
  outside_count_ += static_cast<int>(notes.size());
  if (!outside_batch_->isActive()) outside_batch_->start(900);
}

void MainWindow::populate_jobs_menu() {
  auto* menu = status_jobs_pill_->menu();
  menu->clear();
  menu->addAction(tr("Open Job Queue"), this, [this] { navigate_to("jobs"); });
  // Every job and run in progress, and the review queue: also there when the strip is hidden.
  auto* in_progress = menu->addAction(tr("Jobs in progress…"), this, [this] {
    if (pipeline_strip_) pipeline_strip_->show_list(status_jobs_pill_);
  });
  in_progress->setObjectName(QStringLiteral("jobsInProgressAction"));
  menu->addAction(tr("Browse recorded runs…"), this, [this] { records::browse(this); });
  auto* runs = menu->addMenu(tr("Open or pin a run"));
  auto ids = job_names_.keys();
  ids.sort();
  for (const auto& id : ids) {
    auto label = job_names_.value(id) + " · " + id.left(10);
    runs->addAction(label.replace("&", "&&"), this, [this, id] { open_record(id); });
  }
  runs->setEnabled(!ids.isEmpty());
  menu->addSection(tr("Recent job notices"));
  if (recent_jobs_.empty()) menu->addAction(tr("No notifications this session"))->setEnabled(false);
  for (auto it = recent_jobs_.rbegin(); it != recent_jobs_.rend(); ++it) {
    const auto id = QString::fromStdString(it->job_id);
    auto label = QString::fromStdString(it->title).replace("&", "&&");
    auto* action = menu->addAction(label, this, [this, id] { open_record(id); });
    action->setToolTip(QString::fromStdString(it->detail));
    action->setData(id);
  }
  menu->setToolTipsVisible(true);
}

void MainWindow::refresh_pins() {
  if (!pin_strip_) return;
  while (auto* item = pin_strip_->takeAt(0)) {
    if (auto* w = item->widget()) w->deleteLater();
    delete item;
  }
  pinned_runs_->setVisible(!pinned_ids_.isEmpty());
  pin_strip_->addWidget(new QLabel(tr("Pinned"), pinned_runs_));
  for (const auto& id : pinned_ids_) {
    const auto name = job_names_.value(id, tr("Unavailable"));
    auto* pin = new QPushButton(name.left(22).replace("&", "&&") + " · " + id.left(8), pinned_runs_);
    pin->setToolTip(id);
    pin->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Preferred);
    connect(pin, &QPushButton::clicked, this, [this, id] {
      qInfo("run pins: opened");
      open_record(id);
    });
    pin_strip_->addWidget(pin, 1);
    auto* remove = new QPushButton("×", pinned_runs_);
    remove->setAccessibleName(tr("Unpin %1").arg(name));
    connect(remove, &QPushButton::clicked, this, [this, id] {
      pinned_ids_.removeAll(id);
      refresh_pins();
    });
    pin_strip_->addWidget(remove);
  }
}

void MainWindow::open_record(const QString& id) {
  if (!api_ || id.isEmpty() || id == "." || id == "..") return;
  auto* dialog = new QDialog(this);
  dialog->setWindowTitle(tr("Run %1").arg(id));
  dialog->setAttribute(Qt::WA_DeleteOnClose);
  dialog->resize(580, 400);
  auto* column = new QVBoxLayout(dialog);
  auto* details = new QPlainTextEdit(tr("Loading…"), dialog);
  details->setReadOnly(true);
  column->addWidget(details);
  auto* config = new QPushButton(tr("Curves and effective settings"), dialog);
  config->setEnabled(false);
  column->addWidget(config);
  auto* pin = new QPushButton(tr("Pin to dashboard"), dialog);
  pin->setObjectName("pinRun");
  pin->setEnabled(!pinned_ids_.contains(id) && pinned_ids_.size() < 4);
  column->addWidget(pin);
  connect(pin, &QPushButton::clicked, dialog, [this, id, dialog, origin = api_->base_url().origin] {
    if (api_->base_url().origin == origin && !pinned_ids_.contains(id) && pinned_ids_.size() < 4) {
      pinned_ids_ << id;
      qInfo("run pins: pinned");
      refresh_pins();
    }
    dialog->close();
  });
  dialog->open();
  ApiRequest request;
  request.path = "/workbench/runs/" + QString::fromLatin1(QUrl::toPercentEncoding(id));
  request.timeout_ms = 10000;
  api_->send(request, dialog, [details, id, config, dialog](const ApiResponse& reply) {
    auto row = reply.json.object();
    if (row.contains("run")) row = row["run"].toObject();
    if (reply.ok && row["id"].toString() == id) {
      config->setEnabled(true);
      connect(config, &QPushButton::clicked, dialog, [dialog, row] { records::show_record(dialog, records::reply_run(row, "workbench")); });
      details->setPlainText(records::project(row, "workbench").summary() + "\n\n" + QString::fromUtf8(QJsonDocument(row).toJson()));
    } else {
      details->setPlainText(tr("Run unavailable · %1").arg(id));
    }
  });
}

}  // namespace rp::dashboard
