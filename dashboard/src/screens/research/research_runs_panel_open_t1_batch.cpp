#include "research_runs_panel.hpp"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QDateTime>
#include <QDialogButtonBox>
#include <QFont>
#include <QFormLayout>
#include <QFrame>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPixmap>
#include <QPlainTextEdit>
#include <QPointer>
#include <QPushButton>
#include <QRegularExpression>
#include <QUrl>
#include <QScrollArea>
#include <QSignalBlocker>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTimer>
#include <QToolButton>
#include <QVBoxLayout>
#include <algorithm>
#include "ui/frame/layout_store.hpp"
#include "ui/frame/screen_status_strip.hpp"
#include "research_insights_panels.hpp"
#include "research_net.hpp"
#include "research_runs_panel_detail.hpp"





namespace rp::dashboard::research {
using namespace detail_research_runs_panel;


void RunsPanel::open_t1_batch(const std::string& shot, int seed) {
  if (!client_) {
    status_strip_->set_error(tr("Control server is offline."));
    return;
  }
  const QString path = qs(t1_batch_preview_path(shot, seed));
  status_strip_->set_loading(tr("Listing images for this shot and seed…"));
  client_->get(path, this, [this, shot, seed](const HttpResult& r) {
    if (!r.ok) {
      status_strip_->set_error(tr("Could not list this shot and seed: %1").arg(r.error));
      return;
    }
    T1BatchPreview preview;
    std::string err;
    if (!parse_t1_batch_preview(r.body_str(), preview, &err) || preview.shot != shot ||
        preview.seed != seed) {
      status_strip_->set_error(tr("Could not read the shot+seed list."));
      return;
    }
    status_strip_->clear();
    if (t1_batch_dialog_) {
      t1_batch_dialog_->close();
      t1_batch_dialog_ = nullptr;
    }
    auto* dlg = new QDialog(this);
    t1_batch_dialog_ = dlg;
    dlg->setObjectName("researchT1BatchDialog");
    dlg->setAttribute(Qt::WA_DeleteOnClose);
    dlg->setWindowTitle(tr("Mark this shot + seed T1-checked across runs"));
    dlg->setModal(true);
    auto* layout = new QVBoxLayout(dlg);
    auto* summary = new QLabel(qs(t1_batch_summary(preview)), dlg);
    summary->setObjectName("researchT1BatchSummary");
    summary->setWordWrap(true);
    layout->addWidget(summary);
    auto* hint = new QLabel(tr("Shot %1, seed %2. Confirm only after you have looked at every thumbnail.")
                                .arg(qs(preview.shot), QString::number(preview.seed)),
                            dlg);
    hint->setWordWrap(true);
    hint->setStyleSheet("color: #8f9bb3;");
    layout->addWidget(hint);
    auto* scroll = new QScrollArea(dlg);
    scroll->setWidgetResizable(true);
    scroll->setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    scroll->setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    scroll->setMinimumHeight(110);
    auto* strip = new QWidget(scroll);
    auto* row = new QHBoxLayout(strip);
    row->setContentsMargins(0, 0, 0, 0);
    const QSize thumb(120, 68);
    std::vector<T1BatchImage> shown;
    for (const auto& image : preview.images) {
      if (preview.would_mark > 0 && image.checked) continue;
      shown.push_back(image);
    }
    if (shown.empty()) shown = preview.images;
    for (const auto& image : shown) {
      auto* cell = new QWidget(strip);
      auto* col = new QVBoxLayout(cell);
      col->setContentsMargins(0, 0, 0, 0);
      auto* pic = new QLabel(tr("loading…"), cell);
      pic->setFixedSize(thumb);
      pic->setAlignment(Qt::AlignCenter);
      pic->setStyleSheet("background: #1b1f2a; color: #8f9bb3;");
      auto* cap = new QLabel(qs(image.run), cell);
      cap->setMaximumWidth(thumb.width());
      cap->setWordWrap(true);
      if (image.checked) cap->setText(cap->text() + tr("\n(already checked)"));
      col->addWidget(pic);
      col->addWidget(cap);
      row->addWidget(cell);
      if (client_) {
        const QString img = qs(image_route(image.run, ImageRef{ImageSet::Run, image.file}));
        QPointer<QLabel> hold(pic);
        client_->load_image(img, thumb, pic, [hold](const QImage& loaded, const QString& error) {
          if (!hold) return;
          if (loaded.isNull()) {
            hold->setText(error.isEmpty() ? tr("image failed") : error);
            return;
          }
          hold->setPixmap(QPixmap::fromImage(loaded));
        });
      }
    }
    row->addStretch();
    scroll->setWidget(strip);
    layout->addWidget(scroll);
    auto* buttons = new QDialogButtonBox(dlg);
    auto* confirm = buttons->addButton(tr("Mark %n image(s) T1-checked", nullptr, preview.would_mark),
                                       QDialogButtonBox::AcceptRole);
    confirm->setObjectName("researchT1BatchConfirm");
    confirm->setEnabled(preview.would_mark > 0);
    auto* undo = buttons->addButton(tr("Undo this batch"), QDialogButtonBox::ActionRole);
    undo->setObjectName("researchT1BatchUndo");
    undo->setEnabled(false);
    auto* close = buttons->addButton(QDialogButtonBox::Close);
    layout->addWidget(buttons);
    connect(close, &QPushButton::clicked, dlg, &QDialog::reject);
    connect(dlg, &QDialog::finished, this, [this, dlg](int) {
      if (t1_batch_dialog_ == dlg) t1_batch_dialog_ = nullptr;
    });
    QPointer<QLabel> summary_hold(summary);
    QPointer<QPushButton> confirm_hold(confirm);
    QPointer<QPushButton> undo_hold(undo);
    connect(confirm, &QPushButton::clicked, this, [this, shot, seed, dlg, summary_hold, confirm_hold, undo_hold] {
      if (!client_) return;
      if (confirm_hold) confirm_hold->setEnabled(false);
      const std::string body = std::string("{\"shot\":\"") + shot + "\",\"seed\":" + std::to_string(seed) + "}";
      client_->post("/research/runs/t1-batch", body, this,
                    [this, dlg, summary_hold, confirm_hold, undo_hold](const HttpResult& r) {
                      if (!r.ok) {
                        if (confirm_hold) confirm_hold->setEnabled(true);
                        if (summary_hold) summary_hold->setText(tr("Could not mark T1: %1").arg(r.error));
                        status_strip_->set_error(tr("T1 batch was not saved: %1").arg(r.error));
                        return;
                      }
                      T1BatchResult applied;
                      if (!parse_t1_batch_result(r.body_str(), applied)) {
                        if (confirm_hold) confirm_hold->setEnabled(true);
                        if (summary_hold) summary_hold->setText(tr("Could not read the batch result."));
                        return;
                      }
                      if (!applied.batch_id.empty()) last_t1_batch_id_ = qs(applied.batch_id);
                      undo_t1_btn_->setEnabled(has_detail_ && !last_t1_batch_id_.isEmpty());
                      if (summary_hold) {
                        summary_hold->setText(tr("Marked %n image(s) T1-checked. You can undo this batch.",
                                                 nullptr, applied.marked));
                      }
                      if (undo_hold) undo_hold->setEnabled(!applied.batch_id.empty());
                      if (!selected_.empty()) load_detail(selected_, false);
                      if (!compare_name_.empty()) load_detail(compare_name_, true);
                      status_strip_->settle();
                      emit status_message(tr("Marked %n image(s) T1-checked.", nullptr, applied.marked));
                    });
    });
    connect(undo, &QPushButton::clicked, this, [this, dlg, summary_hold, undo_hold] {
      undo_last_t1_batch();
      Q_UNUSED(dlg);
      Q_UNUSED(summary_hold);
      Q_UNUSED(undo_hold);
    });
    dlg->show();
  });
}

void RunsPanel::undo_last_t1_batch() {
  if (!client_ || last_t1_batch_id_.isEmpty()) return;
  const std::string body = std::string("{\"batch_id\":\"") + last_t1_batch_id_.toStdString() + "\"}";
  undo_t1_btn_->setEnabled(false);
  if (auto* undo = t1_batch_dialog_ ? t1_batch_dialog_->findChild<QPushButton*>("researchT1BatchUndo") : nullptr) {
    undo->setEnabled(false);
  }
  client_->post("/research/runs/t1-batch/undo", body, this, [this](const HttpResult& r) {
    if (!r.ok) {
      undo_t1_btn_->setEnabled(!last_t1_batch_id_.isEmpty());
      if (auto* undo = t1_batch_dialog_ ? t1_batch_dialog_->findChild<QPushButton*>("researchT1BatchUndo") : nullptr) {
        undo->setEnabled(true);
      }
      status_strip_->set_error(tr("T1 batch was not undone: %1").arg(r.error));
      return;
    }
    T1BatchUndo undone;
    if (!parse_t1_batch_undo(r.body_str(), undone)) {
      status_strip_->set_error(tr("Could not read the undo result."));
      return;
    }
    last_t1_batch_id_.clear();
    undo_t1_btn_->setEnabled(false);
    if (t1_batch_dialog_) {
      if (auto* summary = t1_batch_dialog_->findChild<QLabel*>("researchT1BatchSummary")) {
        summary->setText(tr("Restored %n previous T1 check(s).", nullptr, undone.restored));
      }
    }
    if (!selected_.empty()) load_detail(selected_, false);
    if (!compare_name_.empty()) load_detail(compare_name_, true);
    status_strip_->settle();
    emit status_message(tr("Restored %n previous T1 check(s).", nullptr, undone.restored));
  });
}

void RunsPanel::open_zoom(const QString& title, const QString& path) {

  auto* dlg = new QDialog(this);
  dlg->setAttribute(Qt::WA_DeleteOnClose);
  dlg->setWindowTitle(title);
  dlg->resize(1240, 760);
  auto* v = new QVBoxLayout(dlg);
  auto* scroll = new QScrollArea(dlg);
  scroll->setAlignment(Qt::AlignCenter);
  auto* label = new QLabel(tr("loading…"), scroll);
  label->setAlignment(Qt::AlignCenter);
  scroll->setWidget(label);
  scroll->setWidgetResizable(true);
  v->addWidget(scroll, 1);
  auto* hint = new QLabel(tr("Full resolution. Esc closes."), dlg);
  hint->setStyleSheet("color: #8f9bb3;");
  v->addWidget(hint);
  if (client_) {
    QPointer<QLabel> lp(label);
    client_->load_image(path, QSize(), label, [lp](const QImage& img, const QString& err) {
      if (!lp) return;
      if (img.isNull()) lp->setText(QObject::tr("image failed: %1").arg(err));
      else lp->setPixmap(QPixmap::fromImage(img));
    });
  }
  dlg->show();
}

// --- launch & job -------------------------------------------------------------

void RunsPanel::open_launch_dialog() {
  if (!launch_dialog_) {
    launch_dialog_ = new LaunchDialog(this);
    launch_dialog_->on_submit = [this](const LaunchForm& f) { submit_launch(f); };
    launch_dialog_->on_submit_sweep = [this](const LaunchForm& f, const std::vector<std::string>& values) {
      submit_sweep(f, values);
    };
  }
  std::vector<std::string> names;
  for (const auto& r : runs_) names.push_back(r.name);
  launch_dialog_->set_runs(names, qs(selected_));
  launch_dialog_->show_error(QString());
  launch_dialog_->set_busy(false);
  launch_dialog_->show();
  launch_dialog_->raise();
  launch_dialog_->activateWindow();
}

void RunsPanel::submit_launch(const LaunchForm& form) {
  if (!client_) return;
  // No "one job at a time" refusal here: the launcher runs one job per GPU slot and
  // queues the rest, so a launch while another job runs is fine.
  launch_dialog_->set_busy(true);
  client_->post("/research/runs", launch_body_json(form), this, [this](const HttpResult& r) {
    if (launch_dialog_) launch_dialog_->set_busy(false);
    if (!r.ok) {
      const QString msg = qs(launch_error_text(r.status, r.body_str()));
      if (launch_dialog_) launch_dialog_->show_error(msg);
      emit status_message(msg);
      return;
    }
    LaunchJob job;
    std::string err;
    if (!parse_job_json(r.body_str(), job, &err)) {
      if (launch_dialog_) {
        launch_dialog_->show_error(tr("Launched, but the job reply was unreadable: %1").arg(qs(err)));
      }
      return;
    }
    if (launch_dialog_) launch_dialog_->accept();
    // The job box keeps following a job that is still going; the Queue view shows them all.
    if (job_.id.empty() || job_is_terminal(job_.status)) show_job(job);
    else if (queue_->isVisible()) queue_->poll();
    emit status_message(tr("Research: experiment %1 %2").arg(qs(job.name), qs(job.status)));
  });
}

void RunsPanel::submit_sweep(const LaunchForm& form, const std::vector<std::string>& values) {
  if (!client_) return;
  launch_dialog_->set_busy(true);
  client_->post("/research/runs/sweep", sweep_body_json(form, values), this, [this](const HttpResult& r) {
    if (launch_dialog_) launch_dialog_->set_busy(false);
    if (!r.ok) {
      const QString msg = qs(launch_error_text(r.status, r.body_str()));
      if (launch_dialog_) launch_dialog_->show_error(msg);
      emit status_message(msg);
      return;
    }
    std::vector<LaunchJob> jobs;
    std::string err;
    if (!parse_jobs_json(r.body_str(), jobs, &err) || jobs.empty()) {
      if (launch_dialog_) {
        launch_dialog_->show_error(tr("Queued, but the sweep reply was unreadable: %1").arg(qs(err)));
      }
      return;
    }
    if (launch_dialog_) launch_dialog_->accept();
    // The job box follows the first job; the Queue view shows them all.
    if (job_.id.empty() || job_is_terminal(job_.status)) show_job(jobs.front());
    emit status_message(tr("Research: sweep queued %n job(s)", nullptr, static_cast<int>(jobs.size())));
    if (queue_->isVisible()) queue_->poll();
  });
}

QString RunsPanel::job_status_text() const {
  return job_box_->isVisible() ? job_status_->text() : QString();
}

void RunsPanel::show_job(const LaunchJob& job) {
  const bool was_terminal = job_is_terminal(job_.status);
  const std::string prev_id = job_.id;
  job_ = job;
  job_box_->show();
  QString status = tr("%1 — %2").arg(qs(job.name.empty() ? job.id : job.name), qs(job.status));
  if (job.status == "waiting_gpu") status += tr(" (waiting for a free GPU slot)");
  if (job.slot.known) status += tr(" on %1").arg(qs(slot_badge(job.slot)));
  if (job.has_result) {
    status += "\n" + tr("DEV %1   EVAL %2").arg(triple_text(job.result_dev), triple_text(job.result_eval));
  }
  QString css = "font-weight: bold;";
  if (job.status == "failed") css += "color: #eb3b5a;";
  else if (job.status == "done") css += "color: #26a65b;";
  else if (job.status == "cancelled") css += "color: #8f9bb3;";
  job_status_->setStyleSheet(css);
  job_status_->setText(status);
  QStringList lines;
  for (const auto& l : job.log_tail) lines << qs(l);
  job_log_->setPlainText(lines.join("\n"));
  job_log_->moveCursor(QTextCursor::End);
  const bool terminal = job_is_terminal(job.status);
  job_cancel_->setEnabled(!terminal);
  if (terminal) {
    job_timer_->stop();
    if (job.status == "done" && (!was_terminal || prev_id != job.id)) {
      pending_select_ = job.name;
      reload();  // also picks up the next queued job (a sweep)
    } else if (!was_terminal || prev_id != job.id) {
      fetch_jobs();  // follow the next queued job, if any
    }
  } else if (!job_timer_->isActive()) {
    job_timer_->start();
  }
  emit job_updated(qs(job.status));
}

void RunsPanel::poll_job() {
  if (!client_ || job_.id.empty()) {
    job_timer_->stop();
    return;
  }
  client_->get("/research/runs/jobs/" + qs(url_encode_component(job_.id)), this,
               [this](const HttpResult& r) {
                 if (!r.ok) {
                   job_status_->setText(tr("Job status unavailable: %1").arg(r.error));
                   return;
                 }
                 LaunchJob job;
                 if (parse_job_json(r.body_str(), job)) show_job(job);
               });
}

void RunsPanel::cancel_job() {
  if (!client_ || job_.id.empty() || job_is_terminal(job_.status)) return;
  job_cancel_->setEnabled(false);
  client_->post("/research/runs/jobs/" + qs(url_encode_component(job_.id)) + "/cancel", "{}", this,
                [this](const HttpResult& r) {
                  if (!r.ok) {
                    job_cancel_->setEnabled(true);
                    job_status_->setText(tr("Cancel failed: %1").arg(r.error));
                    return;
                  }
                  LaunchJob job;
                  if (parse_job_json(r.body_str(), job)) show_job(job);
                  else poll_job();
                });
}

}  // namespace rp::dashboard::research
