#include "jobs_screen.hpp"

#include <QEvent>
#include <QFile>
#include <QFileDialog>
#include <QFont>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QPixmap>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::jobs {

void JobQueueWidget::load_workbench_jobs() {
  api_.get("/workbench/runs", [this](const rp::dashboard::ApiResponse& rep) {
    const QByteArray& body = rep.raw_body;
    if (rep.ok) {
      std::vector<WorkbenchJobRecord> parsed;
      if (parse_workbench_jobs_json(std::string_view(body.constData(), body.size()), parsed)) {
        wb_jobs_ = std::move(parsed);
        refresh_workbench_list();
        if (!selected_wb_id_.empty()) poll_selected_workbench_job(true);
      }
    }
  });
}

void JobQueueWidget::refresh_workbench_list() {
  wb_runs_list_->blockSignals(true);
  wb_runs_list_->clear();
  int select_row = -1;
  for (size_t i = 0; i < wb_jobs_.size(); ++i) {
    const auto& r = wb_jobs_[i];
    const QString gpu_tag =
        r.gpu ? QStringLiteral(" [GPU:%1]").arg(r.gpu_slot) : QStringLiteral(" [CPU]");
    wb_runs_list_->addItem(
        QStringLiteral("[%1] %2 · %3%4 (ckpts: %5)")
            .arg(QString::fromStdString(r.status),
                 QString::fromStdString(r.kind),
                 QString::fromStdString(r.name),
                 gpu_tag, QString::number(r.checkpoint_count)));
    if (r.id == selected_wb_id_) select_row = static_cast<int>(i);
  }
  if (select_row >= 0) {
    wb_runs_list_->setCurrentRow(select_row);
  } else if (!wb_jobs_.empty() && selected_wb_id_.empty()) {
    selected_wb_id_ = wb_jobs_[0].id;
    wb_runs_list_->setCurrentRow(0);
  }
  wb_runs_list_->blockSignals(false);
}

void JobQueueWidget::poll_selected_workbench_job(bool reset_cursors) {
  if (selected_wb_id_.empty()) return;
  if (reset_cursors) {
    wb_log_seq_ = 0;
    wb_metric_seq_ = 0;
    wb_ckpt_seq_ = 0;
    wb_logs_view_->clear();
    wb_metrics_list_->clear();
    wb_ckpts_list_->clear();
  }
  const QString path =
      QStringLiteral("/workbench/runs/%1?since_log=%2&since_metric=%3&since_checkpoint=%4")
          .arg(QString::fromStdString(selected_wb_id_), QString::number(wb_log_seq_),
               QString::number(wb_metric_seq_), QString::number(wb_ckpt_seq_));
  api_.get(path, [this](const rp::dashboard::ApiResponse& rep) {
    const QByteArray& body = rep.raw_body;
    if (rep.ok) {
      WorkbenchJobRecord rec;
      WorkbenchJobStream stream;
      if (parse_workbench_job_detail_json(std::string_view(body.constData(), body.size()),
                                          rec, stream)) {
        wb_log_seq_ = stream.next_log_seq;
        wb_metric_seq_ = stream.next_metric_seq;
        wb_ckpt_seq_ = stream.next_checkpoint_seq;
        for (const auto& line : stream.log_lines) {
          wb_logs_view_->appendPlainText(QString::fromStdString(line));
        }
        for (const auto& m : stream.metric_lines) {
          wb_metrics_list_->addItem(QString::fromStdString(m));
        }
        for (const auto& c : stream.checkpoint_paths) {
          wb_ckpts_list_->addItem(QString::fromStdString(c));
        }
        if (rec.is_terminal()) {
          wb_poll_timer_->stop();
        } else if (!wb_poll_timer_->isActive()) {
          wb_poll_timer_->start();
        }
      }
    }
  });
}

void JobQueueWidget::launch_workbench_job() {
  const std::string kind = wb_kind_combo_->currentText().toStdString();
  const std::string name = wb_name_edit_->text().trimmed().isEmpty()
      ? (kind + "-run")
      : wb_name_edit_->text().trimmed().toStdString();
  const std::string payload = build_workbench_job_payload(
      kind, name, wb_gpu_check_->isChecked(), wb_slot_spin_->value(),
      wb_dry_run_check_->isChecked(), {});
  post_json("/workbench/runs", payload, [this](const QByteArray& body) {
    WorkbenchJobRecord rec;
    WorkbenchJobStream stream;
    if (parse_workbench_job_detail_json(std::string_view(body.constData(), body.size()),
                                        rec, stream)) {
      selected_wb_id_ = rec.id;
      set_feedback(QStringLiteral("Launched workbench %1 run %2.")
                       .arg(QString::fromStdString(rec.kind),
                            QString::fromStdString(rec.name)),
                   false);
      load_workbench_jobs();
    }
  });
}

void JobQueueWidget::stop_selected_workbench_job() {
  if (selected_wb_id_.empty()) return;
  const QString path =
      QStringLiteral("/workbench/runs/%1/stop").arg(QString::fromStdString(selected_wb_id_));
  post_json(path, "{}", [this](const QByteArray&) {
    set_feedback(QStringLiteral("Requested stop for workbench run %1.")
                     .arg(QString::fromStdString(selected_wb_id_)),
                 false);
    load_workbench_jobs();
  });
}

}  // namespace rp::dashboard::jobs
