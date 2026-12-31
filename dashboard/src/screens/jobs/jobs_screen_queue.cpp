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

void JobQueueWidget::sync_queue_status(int shown, int total) {
  if (!status_strip_) return;
  using State = rp::dashboard::common::ScreenStatusStrip::State;
  const State state = status_strip_->state();
  if (state == State::Loading || state == State::Error) return;
  if (total <= 0) {
    status_strip_->set_empty(
        QStringLiteral("No jobs in the queue"),
        QStringLiteral("Queue a job on the left, or press F5 to reload from the control server."));
    return;
  }
  if (shown <= 0) {
    status_strip_->set_empty(
        QStringLiteral("No jobs match this filter"),
        QStringLiteral("Clear the filter or choose another status to see the rest of the queue."));
    return;
  }
  if (state == State::Empty) status_strip_->clear();
}

void JobQueueWidget::complete_fetch_leg() {
  if (!status_strip_ || in_flight_ <= 0) return;
  if (--in_flight_ != 0) return;
  if (status_strip_->state() == rp::dashboard::common::ScreenStatusStrip::State::Loading) {
    status_strip_->settle();
  }
  const int shown = jobs_list_ ? jobs_list_->count() : 0;
  sync_queue_status(shown, static_cast<int>(jobs_.size()));
}

bool JobQueueWidget::eventFilter(QObject* watched, QEvent* event) {
  if (event->type() != QEvent::KeyPress) return QWidget::eventFilter(watched, event);
  const auto* key = static_cast<const QKeyEvent*>(event);
  const Qt::KeyboardModifiers mods = key->modifiers() & ~Qt::KeypadModifier;
  if (mods != Qt::NoModifier) return QWidget::eventFilter(watched, event);
  if (key->key() == Qt::Key_F5) {
    reload();
    return true;
  }
  if (watched == jobs_list_) {
    if (key->key() == Qt::Key_J || key->key() == Qt::Key_Down) {
      move_job_selection(1);
      return true;
    }
    if (key->key() == Qt::Key_K || key->key() == Qt::Key_Up) {
      move_job_selection(-1);
      return true;
    }
  }
  return QWidget::eventFilter(watched, event);
}

void JobQueueWidget::reload() {
  status_strip_->set_loading(QStringLiteral("Loading the job queue…"));
  ++in_flight_;
  ++in_flight_;
  if (feedback_label_->isVisible() &&
      feedback_label_->styleSheet().contains("#eb3b5a")) {
    feedback_label_->hide();
  }
  api_.get("/workflows", [this](const rp::dashboard::ApiResponse& wf_rep) {
    const QByteArray& body = wf_rep.raw_body;
    if (wf_rep.ok) {
      std::vector<std::string> wfs;
      std::string parse_err;
      if (parse_workflows_json(std::string_view(body.constData(), body.size()), wfs, &parse_err)) {
        set_workflows(wfs);
      } else {
        const QString err = QString::fromStdString(
            parse_err.empty() ? "Invalid JSON for /workflows" : parse_err);
        set_feedback(err, true);
        status_strip_->set_error(err);
      }
      complete_fetch_leg();
    } else {
      in_flight_ = 0;
      const QString err = wf_rep.error;
      set_feedback(err, true);
      status_strip_->set_error(err);
    }
  });

  load_workbench_jobs();
  load_pipeline_jobs();
  load_research_jobs();
  api_.get("/jobs", [this](const rp::dashboard::ApiResponse& jobs_rep) {
    const QByteArray& body = jobs_rep.raw_body;
    if (jobs_rep.ok) {
      std::vector<JobRecord> list;
      std::string parse_err;
      if (parse_jobs_list_json(std::string_view(body.constData(), body.size()), list, &parse_err)) {
        set_jobs(list);
      } else {
        const QString err = QString::fromStdString(
            parse_err.empty() ? "Invalid JSON for /jobs" : parse_err);
        set_feedback(err, true);
        status_strip_->set_error(err);
      }
      complete_fetch_leg();
    } else {
      in_flight_ = 0;
      const QString err = jobs_rep.error;
      set_feedback(err, true);
      status_strip_->set_error(err);
    }
  });
}

void JobQueueWidget::refresh_list() {
  auto filtered = filter_jobs(jobs_, filter_, search_edit_->text().toStdString());
  const QString sort_order = sort_combo_ ? sort_combo_->currentData().toString()
                                         : QStringLiteral("newest");
  if (sort_order == "oldest") {
    std::reverse(filtered.begin(), filtered.end());
  } else if (sort_order == "rating_desc") {
    std::stable_sort(filtered.begin(), filtered.end(), [](const JobRecord& a, const JobRecord& b) {
      const int ra = a.overseer_rating.value_or(-1);
      const int rb = b.overseer_rating.value_or(-1);
      return ra > rb;
    });
  } else if (sort_order == "title_asc") {
    std::stable_sort(filtered.begin(), filtered.end(), [](const JobRecord& a, const JobRecord& b) {
      return QString::fromStdString(a.display_title()).toLower() <
             QString::fromStdString(b.display_title()).toLower();
    });
  }
  jobs_count_label_->setText(QString::fromStdString(
      format_showing_count(filtered.size(), jobs_.size())));
  sync_queue_status(static_cast<int>(filtered.size()), static_cast<int>(jobs_.size()));

  jobs_list_->blockSignals(true);
  jobs_list_->clear();
  int select_row = -1;
  for (size_t i = 0; i < filtered.size(); ++i) {
    const auto& j = filtered[i];
    QString line = QString("[%1] %2 · %3")
                       .arg(QString::fromStdString(j.status),
                            QString::fromStdString(j.display_title()),
                            QString::fromStdString(j.short_id()));
    if (j.has_image) line += " · PNG";
    if (j.overseer_rating.has_value()) line += QString(" · ★%1").arg(*j.overseer_rating);
    auto* item = new QListWidgetItem(line, jobs_list_);
    item->setData(Qt::UserRole, QString::fromStdString(j.id));
    if (j.id == selected_id_) select_row = static_cast<int>(i);
  }
  if (select_row >= 0) jobs_list_->setCurrentRow(select_row);
  jobs_list_->blockSignals(false);
}

void JobQueueWidget::refresh_selected_panel() {
  const JobRecord* job = find_selected();
  empty_detail_label_->setVisible(job == nullptr);
  detail_panel_->setVisible(job != nullptr);
  if (!job) {
    if (jobs_.empty()) {
      empty_detail_label_->setText(QStringLiteral(
          "Queue a job on the left, or press F5 to reload the queue."));
    } else if (jobs_list_ && jobs_list_->count() == 0) {
      empty_detail_label_->setText(QStringLiteral(
          "Clear the filter or choose another status to see jobs in this list."));
    } else {
      empty_detail_label_->setText(QStringLiteral(
          "Select a job from the list to attach a PNG, crop, rate, or record a decision."));
    }
    return;
  }

  QString head = QString("<b>%1</b> · seed <code>%2</code> · %3")
                     .arg(QString::fromStdString(job->workflow).toHtmlEscaped(), QString::number(job->seed),
                          QString::fromStdString(job->status).toHtmlEscaped());
  if (job->overseer_rating.has_value()) {
    head += QString(" · rated %1/5").arg(*job->overseer_rating);
  }
  selected_header_->setText(head);

  QStringList meta;
  if (job->width > 0 && job->height > 0) meta << QString("%1×%2 px").arg(job->width).arg(job->height);
  if (!job->image_sha256.empty()) {
    meta << QString("sha256 %1…").arg(QString::fromStdString(job->image_sha256.substr(0, 10)));
  }
  if (job->edit_count > 0) meta << QString("%1 edits").arg(job->edit_count);
  selected_meta_->setText(meta.join(" · "));

  if (!job->has_image) {
    preview_label_->hide();
    preview_label_->clear();
  }
  if (job->overseer_rating.has_value()) rating_spin_->setValue(*job->overseer_rating);
  note_edit_->setPlainText(QString::fromStdString(job->note));

  if (job->comfy.has_value()) {
    comfy_output_->setText(
        QString("%1%2")
            .arg(QString(job->comfy->reachable ? "ComfyUI answered. " : "ComfyUI did not answer. "),
                 QString::fromStdString(job->comfy->batch_command)));
  } else {
    comfy_output_->setText("Probe records the batch command. It does not start generation.");
  }
}

void JobQueueWidget::load_selected_image() {
  const JobRecord* job = find_selected();
  if (!job || !job->has_image) {
    preview_label_->hide();
    return;
  }
  const QString path = QString("/jobs/%1/image").arg(QString::fromStdString(job->id));
  const std::string expected_id = job->id;
  api_.get_bytes(path, [this, expected_id](const rp::dashboard::ApiResponse& rep) {
    if (selected_id_ == expected_id && rep.ok) {
      QPixmap pm;
      if (pm.loadFromData(rep.raw_body)) {
        preview_label_->setPixmap(pm.scaled(320, 240, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        preview_label_->show();
      }
    }
  });
}

void JobQueueWidget::post_json(const QString& path,
                               const std::string& json_body,
                               std::function<void(const QByteArray&)> on_ok) {
  api_.post(path, QByteArray::fromStdString(json_body), [this, cb = std::move(on_ok)](const rp::dashboard::ApiResponse& rep) {
    const QByteArray& body = rep.raw_body;
    if (rep.ok) {
      if (cb) cb(body);
    } else {
      set_feedback(rep.error, true);
    }
  });
}

void JobQueueWidget::queue_job() {
  const std::string payload = build_create_job_payload(
      workflow_combo_->currentText().toStdString(),
      prompt_edit_->toPlainText().toStdString(),
      seed_spin_->value(),
      asset_edit_->text().toStdString());
  post_json("/jobs", payload, [this](const QByteArray& body) {
    JobRecord created;
    if (parse_job_json(std::string_view(body.constData(), body.size()), created)) {
      selected_id_ = created.id;
      set_feedback(QString("Queued %1.").arg(QString::fromStdString(created.short_id())), false);
    }
    reload();
  });
}

void JobQueueWidget::upload_png_file() {
  const JobRecord* job = find_selected();
  if (!job) return;
  const QString file_path = QFileDialog::getOpenFileName(this, "Attach PNG", QString(), "PNG (*.png)");
  if (file_path.isEmpty()) return;
  QFile f(file_path);
  if (!f.open(QIODevice::ReadOnly)) {
    set_feedback("Could not read PNG file.", true);
    return;
  }
  const QByteArray bytes = f.readAll();
  const QString path = QString("/jobs/%1/image").arg(QString::fromStdString(job->id));
  api_.post(path, bytes, [this](const rp::dashboard::ApiResponse& rep) {
    if (rep.ok) {
      set_feedback("PNG attached.", false);
      reload();
      load_selected_image();
    } else {
      set_feedback(rep.error, true);
    }
  }, "image/png");
}

void JobQueueWidget::apply_edit() {
  const JobRecord* job = find_selected();
  if (!job) return;
  CropEditParams p;
  bool ok_w = false;
  bool ok_h = false;
  const int w = crop_w_->text().toInt(&ok_w);
  const int h = crop_h_->text().toInt(&ok_h);
  if (ok_w && ok_h && w > 0 && h > 0) {
    p.x = crop_x_->text().toInt();
    p.y = crop_y_->text().toInt();
    p.w = w;
    p.h = h;
  }
  const int rot = rotate_combo_->currentData().toInt();
  if (rot >= 0) p.rotate = rot;

  const QString path = QString("/jobs/%1/edit").arg(QString::fromStdString(job->id));
  post_json(path, build_edit_job_payload(p), [this](const QByteArray&) {
    set_feedback("Edit applied.", false);
    reload();
    load_selected_image();
  });
}

void JobQueueWidget::undo_edit() {
  const JobRecord* job = find_selected();
  if (!job) return;
  const QString path = QString("/jobs/%1/undo").arg(QString::fromStdString(job->id));
  post_json(path, "{}", [this](const QByteArray&) {
    set_feedback("Restored the original PNG.", false);
    reload();
    load_selected_image();
  });
}

void JobQueueWidget::keep_selected() {
  const JobRecord* job = find_selected();
  if (!job) return;
  const std::string jid = job->id;
  const std::string note = note_edit_->toPlainText().toStdString();
  const int rate = rating_spin_->value();
  post_json(QString("/jobs/%1/rating").arg(QString::fromStdString(jid)),
            build_rating_payload(rate, note),
            [this, jid, note](const QByteArray&) {
              post_json(QString("/jobs/%1/decision").arg(QString::fromStdString(jid)),
                        build_decision_payload("keep", note),
                        [this](const QByteArray&) {
                          set_feedback("Kept under the data directory.", false);
                          reload();
                        });
            });
}

void JobQueueWidget::reject_selected() {
  const JobRecord* job = find_selected();
  if (!job) return;
  const QString path = QString("/jobs/%1/decision").arg(QString::fromStdString(job->id));
  post_json(path, build_decision_payload("reject", note_edit_->toPlainText().toStdString()),
            [this](const QByteArray&) {
              set_feedback("Rejected.", false);
              reload();
            });
}

void JobQueueWidget::probe_comfy() {
  const JobRecord* job = find_selected();
  if (!job) return;
  const QString path = QString("/jobs/%1/comfy").arg(QString::fromStdString(job->id));
  post_json(path, "{}", [this](const QByteArray& body) {
    JobRecord updated;
    if (parse_job_json(std::string_view(body.constData(), body.size()), updated) &&
        updated.comfy.has_value()) {
      set_feedback(updated.comfy->reachable
                       ? "ComfyUI answered."
                       : "ComfyUI did not answer. The command is recorded.",
                   false);
    }
    reload();
  });
}

void JobQueueWidget::reset_layout_state() {
  restoring_layout_ = true;
  {
    const QSignalBlocker b1(filter_combo_);
    const QSignalBlocker b2(sort_combo_);
    const QSignalBlocker b3(search_edit_);
    const QSignalBlocker b4(unified_provider_combo_);
    const QSignalBlocker b5(unified_state_combo_);
    filter_ = JobFilter::All;
    filter_combo_->setCurrentIndex(0);
    sort_combo_->setCurrentIndex(0);
    search_edit_->clear();
    if (unified_provider_combo_) unified_provider_combo_->setCurrentIndex(0);
    if (unified_state_combo_) unified_state_combo_->setCurrentIndex(0);
  }
  if (splitter_) splitter_->setSizes(kColumnWidths);
  restoring_layout_ = false;
  refresh_list();
  refresh_unified_table();
}

QString JobQueueWidget::current_search_filter() const {
  return search_edit_ ? search_edit_->text() : QString();
}
QString JobQueueWidget::current_sort_order() const {
  return sort_combo_ ? sort_combo_->currentData().toString() : QStringLiteral("newest");
}
void JobQueueWidget::set_filters_and_sort(JobFilter filter, const QString& search,
                                          const QString& sort_order) {
  if (int idx = filter_combo_->findData(static_cast<int>(filter)); idx >= 0) {
    filter_combo_->setCurrentIndex(idx);
  }
  search_edit_->setText(search);
  if (int idx = sort_combo_->findData(sort_order); idx >= 0) sort_combo_->setCurrentIndex(idx);
}

}  // namespace rp::dashboard::jobs
