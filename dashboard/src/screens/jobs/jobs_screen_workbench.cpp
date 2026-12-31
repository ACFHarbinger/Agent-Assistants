#include "jobs_screen.hpp"

#include <QAbstractItemView>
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
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include <algorithm>
#include <set>

#include "core/json/json_lite.hpp"

namespace rp::dashboard::jobs {

namespace {

bool json_has_array_field(std::string_view json, const char* key) {
  rp::dashboard::json_lite::Value root;
  if (!rp::dashboard::json_lite::parse(json, root) || !root.is_object()) return false;
  const auto* arr = root.find(key);
  return arr != nullptr && arr->is_array();
}

}  // namespace

void JobQueueWidget::load_workbench_jobs() {
  api_.get("/workbench/runs", [this](const rp::dashboard::ApiResponse& rep) {
    const QByteArray& body = rep.raw_body;
    if (rep.ok) {
      std::vector<WorkbenchJobRecord> parsed;
      const std::string_view sv(body.constData(), body.size());
      if (parse_workbench_jobs_json(sv, parsed)) {
        offline_providers_.erase("workbench");
        wb_jobs_ = std::move(parsed);
        src_workbench_ = unified_from_workbench(wb_jobs_);
        refresh_workbench_list();
        rebuild_unified_jobs();
        if (!selected_wb_id_.empty()) poll_selected_workbench_job(true);
      }
    } else {
      offline_providers_.insert("workbench");
      rebuild_unified_jobs();
    }
  });
}

void JobQueueWidget::load_pipeline_jobs() {
  api_.get("/jobs/pipeline?summary=1", [this](const rp::dashboard::ApiResponse& rep) {
    const QByteArray& body = rep.raw_body;
    if (rep.ok) {
      const std::string_view sv(body.constData(), body.size());
      if (!json_has_array_field(sv, "jobs")) return;
      std::vector<UnifiedJobRecord> parsed;
      if (parse_pipeline_unified_json(sv, parsed)) {
        offline_providers_.erase("pipeline");
        src_pipeline_ = std::move(parsed);
        rebuild_unified_jobs();
      }
    } else {
      offline_providers_.insert("pipeline");
      rebuild_unified_jobs();
    }
  });
}

void JobQueueWidget::load_research_jobs() {
  api_.get("/research/runs/jobs", [this](const rp::dashboard::ApiResponse& rep) {
    const QByteArray& body = rep.raw_body;
    if (rep.ok) {
      const std::string_view sv(body.constData(), body.size());
      if (!json_has_array_field(sv, "jobs")) return;
      std::vector<UnifiedJobRecord> parsed;
      if (parse_research_unified_json(sv, parsed)) {
        offline_providers_.erase("research");
        src_research_ = std::move(parsed);
        rebuild_unified_jobs();
      }
    } else {
      offline_providers_.insert("research");
      rebuild_unified_jobs();
    }
  });
}

void JobQueueWidget::set_unified_sources(const std::vector<UnifiedJobRecord>& artlab,
                                         const std::vector<UnifiedJobRecord>& pipeline,
                                         const std::vector<UnifiedJobRecord>& workbench,
                                         const std::vector<UnifiedJobRecord>& research,
                                         const std::vector<HistoryEntry>& history,
                                         const std::vector<PeakRunSample>& peak_samples,
                                         const std::vector<std::string>& offline_providers) {
  src_artlab_ = artlab;
  src_pipeline_ = pipeline;
  src_workbench_ = workbench;
  src_research_ = research;
  if (!peak_samples.empty()) peak_samples_ = peak_samples;
  offline_providers_.clear();
  for (const auto& p : offline_providers) offline_providers_.insert(p);
  rebuild_unified_jobs(history);
}

void JobQueueWidget::set_peak_samples(const std::vector<PeakRunSample>& samples) {
  peak_samples_ = samples;
  rebuild_unified_jobs();
}

void JobQueueWidget::reconcile_late_history(const std::vector<HistoryEntry>& history) {
  rebuild_unified_jobs(history);
}

QString JobQueueWidget::unified_estimate_summary() const {
  return unified_estimate_label_ ? unified_estimate_label_->text() : QString();
}

void JobQueueWidget::rebuild_unified_jobs(const std::vector<HistoryEntry>& history) {
  std::vector<UnifiedJobRecord> incoming;
  incoming.reserve(src_artlab_.size() + src_pipeline_.size() +
                   src_workbench_.size() + src_research_.size());
  incoming.insert(incoming.end(), src_artlab_.begin(), src_artlab_.end());
  incoming.insert(incoming.end(), src_pipeline_.begin(), src_pipeline_.end());
  incoming.insert(incoming.end(), src_workbench_.begin(), src_workbench_.end());
  incoming.insert(incoming.end(), src_research_.begin(), src_research_.end());

  std::vector<std::string> offline(offline_providers_.begin(), offline_providers_.end());
  unified_jobs_ = join_and_reconcile_jobs(unified_jobs_, incoming, history, peak_samples_, offline);
  refresh_unified_table();
  emit unified_jobs_updated(static_cast<int>(unified_jobs_.size()));
}

void JobQueueWidget::refresh_unified_table() {
  if (!unified_table_) return;

  const std::string provider_filter =
      unified_provider_combo_ ? unified_provider_combo_->currentData().toString().toStdString()
                              : std::string("all");
  const std::string state_filter =
      unified_state_combo_ ? unified_state_combo_->currentData().toString().toStdString()
                           : std::string("all");
  const std::string query = search_edit_ ? search_edit_->text().toStdString() : std::string();

  const auto filtered =
      filter_unified_jobs(unified_jobs_, provider_filter, state_filter, query);

  int c_artlab = 0;
  int c_pipeline = 0;
  int c_workbench = 0;
  int c_research = 0;
  std::set<std::string> pre_gpu_kinds;
  for (const auto& j : unified_jobs_) {
    if (j.provider == "artlab") ++c_artlab;
    else if (j.provider == "pipeline") ++c_pipeline;
    else if (j.provider == "workbench") ++c_workbench;
    else if (j.provider == "research") ++c_research;
    if (j.gpu && j.is_pre_gpu() && !j.kind.empty()) pre_gpu_kinds.insert(j.kind);
  }

  auto fmt_provider = [this](const char* name, int count) {
    QString s = QStringLiteral("%1 %2").arg(QLatin1String(name)).arg(count);
    if (offline_providers_.count(name) > 0) s += QStringLiteral(" (offline)");
    return s;
  };
  if (unified_status_label_) {
    unified_status_label_->setText(
        QStringLiteral("Sources: %1 · %2 · %3 · %4")
            .arg(fmt_provider("artlab", c_artlab), fmt_provider("pipeline", c_pipeline),
                 fmt_provider("workbench", c_workbench), fmt_provider("research", c_research)));
  }

  if (unified_estimate_label_) {
    const std::string cal_kind =
        !pre_gpu_kinds.empty() ? *pre_gpu_kinds.begin() : std::string("train");
    const ResourceEstimate cal = calibrate_resource_estimate(cal_kind, peak_samples_);
    if (cal.visible) {
      unified_estimate_label_->setText(
          QStringLiteral("Pre-GPU estimate: %1").arg(QString::fromStdString(cal.summary_text())));
    } else if (!cal.removed_reason.empty()) {
      unified_estimate_label_->setText(
          QStringLiteral("Pre-GPU estimate: hidden (%1)")
              .arg(QString::fromStdString(cal.removed_reason)));
    } else {
      unified_estimate_label_->setText(QStringLiteral("Pre-GPU estimate: hidden"));
    }
  }

  unified_table_->setUpdatesEnabled(false);
  unified_table_->setRowCount(static_cast<int>(filtered.size()));
  for (int row = 0; row < static_cast<int>(filtered.size()); ++row) {
    const UnifiedJobRecord& j = filtered[static_cast<size_t>(row)];
    auto* prov_item = new QTableWidgetItem(QString::fromStdString(j.provider));
    prov_item->setData(Qt::UserRole, QString::fromStdString(j.composite_key()));
    unified_table_->setItem(row, 0, prov_item);

    auto* id_item = new QTableWidgetItem(QString::fromStdString(j.short_native_id()));
    id_item->setToolTip(QString::fromStdString(j.native_id));
    unified_table_->setItem(row, 1, id_item);

    const QString title_txt =
        QStringLiteral("%1 · %2")
            .arg(QString::fromStdString(j.title), QString::fromStdString(j.kind));
    unified_table_->setItem(row, 2, new QTableWidgetItem(title_txt));

    QString state_txt = QString::fromStdString(j.normalized_state);
    if (!j.native_status.empty() && j.native_status != j.normalized_state) {
      state_txt += QStringLiteral(" (%1)").arg(QString::fromStdString(j.native_status));
    }
    if (j.reconciled_from_history) state_txt += QStringLiteral(" [reconciled]");
    if (j.suspect) state_txt += QStringLiteral(" [suspect]");
    unified_table_->setItem(row, 3, new QTableWidgetItem(state_txt));

    QString gpu_txt = j.gpu
        ? (j.gpu_slot >= 0 ? QStringLiteral("GPU:%1").arg(j.gpu_slot) : QStringLiteral("GPU"))
        : QStringLiteral("CPU");
    if (j.is_pre_gpu() && j.resource_estimate.has_value() && j.resource_estimate->visible) {
      gpu_txt += QStringLiteral(" · %1")
                     .arg(QString::fromStdString(j.resource_estimate->summary_text()));
    }
    unified_table_->setItem(row, 4, new QTableWidgetItem(gpu_txt));

    auto* action_box = new QWidget(unified_table_);
    auto* action_layout = new QHBoxLayout(action_box);
    action_layout->setContentsMargins(2, 1, 2, 1);
    action_layout->setSpacing(4);

    const std::string key = j.composite_key();
    const bool pending = pending_actions_.count(key) > 0;

    if (j.can_cancel && !j.cancel_endpoint.empty()) {
      auto* cancel_btn = new QPushButton(
          pending ? QStringLiteral("Cancelling…") : QStringLiteral("Cancel"), action_box);
      cancel_btn->setEnabled(!pending);
      cancel_btn->setProperty("unifiedAction", QStringLiteral("cancel"));
      cancel_btn->setProperty("unifiedKey", QString::fromStdString(key));
      connect(cancel_btn, &QPushButton::clicked, this,
              [this, key]() { cancel_unified_job(key); });
      action_layout->addWidget(cancel_btn);
    }
    if (j.can_retry && !j.retry_endpoint.empty()) {
      auto* retry_btn = new QPushButton(
          pending ? QStringLiteral("Retrying…") : QStringLiteral("Retry"), action_box);
      retry_btn->setEnabled(!pending);
      retry_btn->setProperty("unifiedAction", QStringLiteral("retry"));
      retry_btn->setProperty("unifiedKey", QString::fromStdString(key));
      connect(retry_btn, &QPushButton::clicked, this,
              [this, key]() { retry_unified_job(key); });
      action_layout->addWidget(retry_btn);
    }
    if (!j.can_cancel && !j.can_retry) {
      auto* ro_lbl = new QLabel(
          j.is_waiting_for_history() ? QStringLiteral("waiting for history")
                                     : QStringLiteral("read-only"),
          action_box);
      ro_lbl->setObjectName(QStringLiteral("mutedLabel"));
      action_layout->addWidget(ro_lbl);
    }
    action_layout->addStretch(1);
    unified_table_->setCellWidget(row, 5, action_box);
  }
  unified_table_->setUpdatesEnabled(true);
}

void JobQueueWidget::cancel_unified_job(const std::string& composite_key) {
  const UnifiedJobRecord* target = nullptr;
  for (const auto& j : unified_jobs_) {
    if (j.composite_key() == composite_key) {
      target = &j;
      break;
    }
  }
  if (!target || !target->can_cancel || target->cancel_endpoint.empty()) return;
  pending_actions_.insert(composite_key);
  refresh_unified_table();

  const QString endpoint = QString::fromStdString(target->cancel_endpoint);
  api_.post(endpoint, QByteArrayLiteral("{}"), [this, composite_key](const rp::dashboard::ApiResponse& rep) {
    pending_actions_.erase(composite_key);
    if (rep.ok) {
      set_feedback(QStringLiteral("Cancel acknowledged by provider."), false);
      reload();
    } else {
      set_feedback(rep.error, true);
      refresh_unified_table();
    }
  });
}

void JobQueueWidget::retry_unified_job(const std::string& composite_key) {
  const UnifiedJobRecord* target = nullptr;
  for (const auto& j : unified_jobs_) {
    if (j.composite_key() == composite_key) {
      target = &j;
      break;
    }
  }
  if (!target || !target->can_retry || target->retry_endpoint.empty() ||
      target->is_waiting_for_history()) {
    return;
  }
  pending_actions_.insert(composite_key);
  refresh_unified_table();

  const QString endpoint = QString::fromStdString(target->retry_endpoint);
  const QByteArray payload = target->retry_payload_json.empty()
      ? QByteArrayLiteral("{}")
      : QByteArray::fromStdString(target->retry_payload_json);
  api_.post(endpoint, payload, [this, composite_key](const rp::dashboard::ApiResponse& rep) {
    pending_actions_.erase(composite_key);
    if (rep.ok) {
      set_feedback(QStringLiteral("Retry accepted by provider."), false);
      reload();
    } else {
      set_feedback(rep.error, true);
      refresh_unified_table();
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
