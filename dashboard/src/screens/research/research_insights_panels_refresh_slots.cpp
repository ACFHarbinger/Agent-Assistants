#include "research_insights_panels.hpp"

#include <QBrush>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSignalBlocker>
#include <QTableWidget>
#include <QTimer>
#include <QTreeWidget>
#include <QTreeWidgetItemIterator>
#include <QVBoxLayout>
#include "research_net.hpp"
#include "research_insights_panels_detail.hpp"




namespace rp::dashboard::research {
using namespace detail_research_insights_panels;


void QueueWatcher::refresh_slots() {
  if (!lock_replied_) return;  // nothing to say before the first lock reply
  slots_ = lock_known_ ? slot_statuses(lock_state_, jobs_data_) : std::vector<SlotStatus>{};
  const bool pool = lock_known_ && !lock_state_.pool.empty();
  if (!lock_known_) {
    gpu_->setText(tr("unknown (%1)").arg(lock_error_));
    gpu_->setStyleSheet("color: #8f9bb3;");
  } else if (pool) {
    gpu_->setText(qs(slot_summary_text(slots_, jobs_data_)));
    gpu_->setStyleSheet("");
  } else if (lock_state_.lock == "held") {  // a server that reports one lock only
    gpu_->setText(tr("held — a render or score is using the GPU"));
    gpu_->setStyleSheet("color: #f39c12; font-weight: bold;");
  } else {
    gpu_->setText(tr("free"));
    gpu_->setStyleSheet("color: #26a65b;");
  }
  const size_t want = pool ? slots_.size() : 0;
  while (slot_labels_.size() > want) {
    slot_labels_.back()->deleteLater();
    slot_labels_.pop_back();
  }
  while (slot_labels_.size() < want) {
    auto* l = new QLabel(this);
    l->setObjectName("researchQueueSlot");
    l->setTextFormat(Qt::RichText);
    l->setWordWrap(true);
    slots_layout_->addWidget(l);
    slot_labels_.push_back(l);
  }
  for (size_t i = 0; i < want; ++i) {
    const SlotStatus& st = slots_[i];
    const char* hex = st.tone == SlotTone::Free   ? "#26a65b"
                      : st.tone == SlotTone::Job  ? "#3d8fe0"
                      : st.tone == SlotTone::Held ? "#f39c12"
                                                  : "#8f9bb3";
    slot_labels_[i]->setText(
        QStringLiteral("<span style='color:%1'>●</span> %2").arg(QString::fromLatin1(hex), qs(st.text).toHtmlEscaped()));
    slot_labels_[i]->setToolTip(qs(slot_tip(st.slot)) +
                                (st.job.empty() ? QString() : "\n" + qs(st.job) + " — " + qs(st.job_status)));
  }
}

void QueueWatcher::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  poll();
  timer_->start();
}

void QueueWatcher::hideEvent(QHideEvent* event) {
  QWidget::hideEvent(event);
  timer_->stop();
}

void QueueWatcher::poll() {
  if (!client_) return;
  // Never stack requests on a slow server, but do not wait for ever either: a round
  // still open after the client's transfer timeout (plus two ticks) is abandoned.
  const int max_skips = client_->transfer_timeout_ms() / std::max(1, timer_->interval()) + 2;
  const int gen = gate_.begin(3, max_skips);
  if (gen < 0) return;
  auto done = [this, gen]() {
    if (gate_.finish(gen)) emit polled();
  };
  auto stale = [this, gen]() { return gen != gate_.generation; };
  client_->get("/research/runs/jobs", this, [this, done, stale](const HttpResult& r) {
    if (stale()) return;
    std::vector<LaunchJob> jobs;
    if (r.ok && parse_jobs_json(r.body_str(), jobs)) {
      set_jobs(jobs);
    } else {
      launcher_->setText(tr("job list unavailable: %1").arg(r.ok ? tr("unreadable reply") : r.error));
      launcher_->setStyleSheet("color: #eb3b5a;");
    }
    done();
  });
  client_->get("/research/comfy/queue", this, [this, done, stale](const HttpResult& r) {
    if (stale()) return;
    if (r.ok) {
      ComfyQueue q;
      if (parse_comfy_queue_json(r.body_str(), q)) {
        comfy_->setText(qs(comfy_queue_text(q)));
        comfy_->setStyleSheet(q.running > 0 ? "color: #26a65b;" : "");
        QStringList tip;
        for (const auto& it : q.items) {
          tip << QStringLiteral("%1 %2%3 · %4 nodes")
                     .arg(qs(it.state), qs(it.prompt_id),
                          it.number ? QStringLiteral(" #%1").arg(*it.number) : QString(),
                          QString::number(it.nodes));
        }
        comfy_->setToolTip(tip.join("\n"));
      } else {
        comfy_->setText(tr("unreadable queue reply"));
      }
    } else if (r.status == 503) {
      comfy_->setText(tr("not answering (is ComfyUI running?)"));
      comfy_->setStyleSheet("color: #eb3b5a;");
      comfy_->setToolTip(qs(server_error_message(r.body_str())));
    } else {
      comfy_->setText(tr("queue unavailable: %1").arg(r.error));
      comfy_->setStyleSheet("color: #8f9bb3;");
    }
    done();
  });
  client_->get("/research/gpu-lock", this, [this, done, stale](const HttpResult& r) {
    if (stale()) return;
    lock_replied_ = true;
    lock_known_ = r.ok && parse_gpu_lock_state_json(r.body_str(), lock_state_);
    lock_error_ = r.ok ? tr("unreadable reply") : r.error;
    refresh_slots();
    done();
  });
}

void QueueWatcher::set_jobs(const std::vector<LaunchJob>& jobs) {
  QString keep;
  if (auto* item = jobs_->currentItem(); item && item->row() < static_cast<int>(jobs_data_.size())) {
    keep = qs(jobs_data_[item->row()].id);
  }
  jobs_data_ = jobs;
  int active = 0;
  for (const auto& j : jobs) active += job_is_terminal(j.status) ? 0 : 1;
  launcher_->setStyleSheet("");
  launcher_->setText(jobs.empty() ? tr("no jobs this session")
                                  : tr("%1 active, %2 total").arg(active).arg(jobs.size()));
  const qint64 now = QDateTime::currentSecsSinceEpoch();
  QSignalBlocker b(jobs_);
  jobs_->setRowCount(static_cast<int>(jobs.size()));
  int select = -1;
  for (int i = 0; i < static_cast<int>(jobs.size()); ++i) {
    const auto& j = jobs[i];
    auto* name = new QTableWidgetItem(qs(j.name));
    name->setToolTip(qs(j.id));
    jobs_->setItem(i, 0, name);
    QString status = qs(j.status);
    if (j.status == "waiting_gpu") status = tr("waiting for GPU");
    auto* st = new QTableWidgetItem(status);
    if (j.status == "failed") st->setForeground(QColor("#eb3b5a"));
    else if (j.status == "done") st->setForeground(QColor("#26a65b"));
    else if (j.status == "running" || j.status == "scoring") st->setForeground(QColor("#3d8fe0"));
    else if (j.status == "cancelled") st->setForeground(QColor("#8f9bb3"));
    jobs_->setItem(i, 1, st);
    QString elapsed = QStringLiteral("—");
    if (j.started) {
      const qint64 secs = std::max<qint64>(0, (j.ended ? *j.ended : now) - *j.started);
      elapsed = QStringLiteral("%1:%2").arg(secs / 60).arg(secs % 60, 2, 10, QLatin1Char('0'));
    }
    jobs_->setItem(i, 2, new QTableWidgetItem(elapsed));
    QString result;
    if (j.has_result && j.result_dev.value) {
      result = tr("DEV %1").arg(qs(format_score(*j.result_dev.value)));
      if (j.result_dev.delta) result += " (" + qs(format_delta(*j.result_dev.delta)) + ")";
    }
    jobs_->setItem(i, 3, new QTableWidgetItem(result));
    QString slot = QStringLiteral("–");
    if (j.slot.known) slot = j.slot.index ? QString::number(*j.slot.index) : QStringLiteral("?");
    auto* slot_item = new QTableWidgetItem(slot);
    slot_item->setTextAlignment(Qt::AlignCenter);
    slot_item->setToolTip(j.slot.known ? qs(slot_tip(j.slot))
                                       : tr("No slot yet: the job takes the first free one."));
    if (!j.slot.known) slot_item->setForeground(QColor("#8f9bb3"));
    jobs_->setItem(i, 4, slot_item);
    QStringList flags;
    if (j.rebase) flags << tr("rebase");
    if (j.extra) flags << tr("extra diagnostics");
    if (!flags.isEmpty()) name->setToolTip(qs(j.id) + "\n" + flags.join(" · "));
    if (!keep.isEmpty() && qs(j.id) == keep) select = i;
  }
  if (select >= 0) jobs_->selectRow(select);
  update_cancel();
  refresh_slots();  // a slot's row names the job that holds it
}

void QueueWatcher::update_cancel() {
  const auto* item = jobs_->currentItem();
  const bool selected = item && jobs_->selectionModel()->hasSelection();
  const int row = selected ? item->row() : -1;
  cancel_->setEnabled(row >= 0 && row < static_cast<int>(jobs_data_.size()) &&
                      !job_is_terminal(jobs_data_[row].status));
}

void QueueWatcher::cancel_selected() {
  const auto* item = jobs_->currentItem();
  if (!client_ || !item) return;
  const int row = item->row();
  if (row < 0 || row >= static_cast<int>(jobs_data_.size())) return;
  const LaunchJob job = jobs_data_[row];
  if (job_is_terminal(job.status)) return;
  cancel_->setEnabled(false);
  client_->post("/research/runs/jobs/" + qs(url_encode_component(job.id)) + "/cancel", "{}", this,
                [this, id = job.id](const HttpResult& r) {
                  if (!r.ok) {
                    launcher_->setText(tr("cancel failed: %1").arg(qs(launch_error_text(r.status, r.body_str()))));
                    launcher_->setStyleSheet("color: #eb3b5a;");
                    update_cancel();
                    return;
                  }
                  emit job_cancelled(qs(id));
                  poll();
                });
}

}  // namespace rp::dashboard::research
