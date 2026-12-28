#include "app/main_window.hpp"

#include <QApplication>
#include <QClipboard>
#include <QDateTime>
#include <QDir>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMenu>
#include <QStyle>

#include <cmath>

#include "core/account.hpp"
#include "core/ca_control.hpp"
#include "core/json/json_lite.hpp"
#include "core/reminder_status.hpp"
#include "core/theme.hpp"
#include "screens/bus/bus_model.hpp"

namespace rp::dashboard {

bool MainWindow::is_offline_banner_visible() const {
  return offline_banner_ != nullptr && !offline_banner_->isHidden();
}

QString MainWindow::offline_banner_text() const {
  return offline_banner_label_ ? offline_banner_label_->text() : QString();
}

QString MainWindow::start_server_button_text() const {
  return start_server_btn_ ? start_server_btn_->text() : QString();
}

QString MainWindow::health_pill_text() const {
  return health_pill_ ? health_pill_->text() : QString();
}

void MainWindow::update_offline_banner(BannerMode mode, const QString& detail) {
  banner_mode_ = mode;
  if (mode != BannerMode::Hidden) {
    ++worktree_generation_;
    ++history_generation_;
    worktree_refresh_.invalidate();
    write_target_.clear();
    update_checkout_title();
    if (status_server_pill_) status_server_pill_->setToolTip(tr("Check control server health"));
  }
  if (!offline_banner_ || !offline_banner_label_) return;
  if (mode == BannerMode::Hidden) {
    offline_banner_->hide();
    place_task_tray();
    return;
  }
  const QString reason =
      detail.trimmed().isEmpty() ? QString("Connection refused") : detail.trimmed();
  if (mode == BannerMode::Crashed) {
    offline_banner_label_->setText(
        QString("Control server stopped unexpectedly (%1) — click Restart server to relaunch.")
            .arg(reason));
    if (start_server_btn_) {
      start_server_btn_->setText("Restart server");
      start_server_btn_->setVisible(launcher_ != nullptr);
    }
  } else if (mode == BannerMode::PortBusy) {
    offline_banner_label_->setText(
        QString("%1 — stop that process or pick a free port on the Server screen (or set CA_CONTROL_URL).")
            .arg(reason));
    if (start_server_btn_) {
      start_server_btn_->setVisible(false);
    }
  } else {
    offline_banner_label_->setText(
        QString("Control server offline (%1) — retrying automatically every 2 s.").arg(reason));
    if (start_server_btn_) {
      start_server_btn_->setText("Start server");
      start_server_btn_->setVisible(launcher_ != nullptr);
    }
  }
  offline_banner_->show();
  place_task_tray();
}

void MainWindow::check_control_health() {
  if (!api_) {
    control_online_ = false;
    health_pill_->setText("Control: no client");
    update_offline_banner(BannerMode::Offline, "No API client configured");
    return;
  }
  if (health_check_in_flight_) return;
  health_check_in_flight_ = true;
  if (!control_online_ && !sign_in_required_ && !is_offline_banner_visible()) {
    health_pill_->setText("Control: checking...");
  }
  // The client outlives this window (an account switch builds a new one), and check_health
  // takes no owner: a reply that comes back after the window is gone finds nobody.
  api_->check_health([this, alive = QPointer<MainWindow>(this)](const ApiResponse& res) {
    if (!alive) return;
    health_check_in_flight_ = false;
    const auto identity = account::parse_health_identity(res.status, res.raw_body.toStdString());
    sign_in_required_ = identity.kind == account::HealthIdentity::Kind::kSignInNeeded;
    const bool is_dashboard_health =
        res.ok && res.status == 200 && ca::is_control_health(res.raw_body.toStdString());
    // A 200 with a null account is sign-in required, not an online session.
    if (sign_in_required_) {
      // Control is up and does not know our token. The session handles the sign-in.
      control_online_ = false;
      status_bar_state_.server_online = true;
      update_status_bar_pills();
      reactivated_online_ = false;
      health_pill_->setText("Control: sign-in required");
      update_offline_banner(BannerMode::Hidden, {});
      footer_status_->setText("The control server requires sign-in");
      if (health_timer_) {
        health_timer_->start(2000);
      }
    } else if (is_dashboard_health) {
      const QString svc = QString::fromLatin1(ca::kControlService);
      const bool was_online = control_online_;
      control_online_ = true;
      status_bar_state_.server_online = true;
      update_status_bar_pills();
      health_pill_->setText("Control: online (" + svc + ")");
      update_offline_banner(BannerMode::Hidden, {});
      if (health_timer_) {
        health_timer_->start(10000);
      }
      refresh_tasks_unread();
      refresh_status_bar();
      if (!was_online || !reactivated_online_) {
        reactivated_online_ = true;
        footer_status_->setText("Control server online");
        if (!active_screen_id_.empty()) {
          if (Screen* cur = screen_by_id(active_screen_id_)) {
            const NavigationRequest req = (active_route_.screen_id == active_screen_id_)
                                              ? active_route_
                                              : NavigationRequest{active_screen_id_, {}};
            cur->on_activated(req);
          }
        }
      }
    } else if (res.status > 0) {
      // Another HTTP server answered on our control port.
      control_online_ = false;
      reactivated_online_ = false;
      health_pill_->setText("Control: port busy");
      const int port = api_ ? api_->base_url().port : ca::kDefaultControlPort;
      const QString msg = QString("Port %1 is taken by another process (HTTP %2, not CA control)")
                              .arg(port)
                              .arg(res.status);
      update_offline_banner(BannerMode::PortBusy, msg);
      footer_status_->setText(msg);
      if (health_timer_) {
        health_timer_->start(2000);
      }
    } else {
      control_online_ = false;
      status_bar_state_.server_online = false;
      update_status_bar_pills();
      reactivated_online_ = false;
      const QString err = res.error.isEmpty() ? QString("Control server unreachable") : res.error;
      if (banner_mode_ == BannerMode::Crashed) {
        health_pill_->setText("Control: crashed");
      } else {
        health_pill_->setText("Control: offline");
        update_offline_banner(BannerMode::Offline, err);
      }
      footer_status_->setText(err);
      if (health_timer_) {
        health_timer_->start(2000);
      }
    }
  });
}

void MainWindow::apply_theme(const std::string& theme_id, bool persist) {
  ThemeOptions next = theme_options_;
  next.theme_id = normalize_theme_id(theme_id);
  apply_theme_options(next, persist);
}

void MainWindow::set_font_scale(double scale, bool persist) {
  const double clamped = clamp_font_scale(scale);
  if (std::fabs(clamped - font_scale_) < 1e-4) return;
  ThemeOptions next = theme_options_;
  next.font_scale = clamped;
  apply_theme_options(next, persist);
}

void MainWindow::step_font_scale_by(int delta_steps) {
  set_font_scale(step_font_scale(font_scale_, delta_steps));
}

void MainWindow::update_status_bar_pills() {
  auto set_pill = [](QPushButton* btn, const std::string& text, const char* tone) {
    if (!btn) return;
    btn->setText(QString::fromStdString(text));
    btn->setProperty("pillTone", QString::fromLatin1(tone));
    if (QStyle* s = btn->style()) {
      s->unpolish(btn);
      s->polish(btn);
    }
  };
  set_pill(status_server_pill_, format_server_pill(status_bar_state_),
           status_bar_state_.server_online ? "ok" : "error");
  const char* gpu_tone = status_bar_state_.gpu_total <= 0
                             ? "muted"
                             : (status_bar_state_.gpu_busy > 0 ? "warn" : "ok");
  set_pill(status_gpu_pill_, format_gpu_pill(status_bar_state_), gpu_tone);
  const char* jobs_tone =
      (status_bar_state_.jobs_running > 0 || status_bar_state_.jobs_queued > 0) ? "warn" : "muted";
  set_pill(status_jobs_pill_, format_jobs_pill(status_bar_state_), jobs_tone);
  const char* bus_tone = status_bar_state_.bus_stale_claims > 0
                             ? "warn"
                             : (status_bar_state_.bus_open_claims > 0 ? "ok" : "muted");
  set_pill(status_bus_pill_, format_bus_pill(status_bar_state_), bus_tone);
  const auto reminder_view = describe_reminder_status(reminder_status_);
  set_pill(status_reminders_pill_, format_reminder_pill(reminder_view),
           reminder_pill_tone(reminder_view));
  if (status_reminders_pill_) {
    status_reminders_pill_->setToolTip(QString::fromStdString(reminder_view.detail));
    status_reminders_pill_->setAccessibleName(QString::fromStdString(
        reminder_view.label + ". " + reminder_view.detail));
  }
  if (font_pct_btn_) {
    font_pct_btn_->setText(QString::fromStdString(format_font_scale_pct(font_scale_)));
  }
}

void MainWindow::ingest_status_payloads(const std::string& gpu_json,
                                        const std::string& jobs_json,
                                        const std::string& bus_json) {
  if (!gpu_json.empty()) parse_gpu_lock_summary(gpu_json, status_bar_state_);
  if (!jobs_json.empty()) {
    int running = 0;
    int queued = 0;
    if (parse_jobs_summary(jobs_json, running, queued)) {
      status_bar_state_.jobs_running = running;
      status_bar_state_.jobs_queued = queued;
    }
    const auto notes = job_notifier_.ingest_json(jobs_json, "jobs");
    const auto doc = QJsonDocument::fromJson(QByteArray::fromStdString(jobs_json)).object();
    const auto values = doc.contains("runs") ? doc["runs"] : doc["jobs"];
    if (values.isArray()) {
      QHash<QString, QString> current;
      for (const auto& value : values.toArray()) {
        const auto row = value.toObject();
        const auto id = row["id"].toString();
        if (!id.isEmpty()) current[id] = row["name"].toString(id);
      }
      if (current != job_names_) {
        job_names_ = current;
        refresh_pins();
      }
    }
    if (!notes.empty()) record_notifications(notes);
  }
  if (!bus_json.empty()) parse_bus_claims_summary(bus_json, status_bar_state_);
  update_status_bar_pills();
}

void MainWindow::update_checkout_title() {
  const auto checkout = repo_root_.empty() ? QStringLiteral("Agent-Assistants")
                                          : QDir(QString::fromStdString(repo_root_)).dirName();
  QString title = tr("Dashboard");
  if (has_local_operator_) title += " — " + QString::fromStdString(local_operator_.name);
  setWindowTitle(title + tr(" · Checkout %1 · Write %2")
                            .arg(checkout, write_target_.isEmpty() ? tr("unknown") : write_target_));
}

void MainWindow::refresh_worktrees() {
  const auto origin = api_->base_url().origin;
  if (worktree_origin_ == origin && worktree_refresh_.isValid() && worktree_refresh_.elapsed() < 30000)
    return;
  if (worktree_origin_ != origin) {
    write_target_.clear();
    recent_jobs_.clear();
    job_names_.clear();
    pinned_ids_.clear();
    refresh_pins();
    job_notifier_.reset();
    update_checkout_title();
  }
  worktree_origin_ = origin;
  worktree_refresh_.start();
  const int generation = ++worktree_generation_;
  ApiRequest request;
  request.path = "/worktrees";
  request.timeout_ms = 10000;
  api_->send(request, this, [this, generation, origin](const ApiResponse& res) {
    if (generation != worktree_generation_ || !control_online_ || api_->base_url().origin != origin) return;
    const auto doc = res.ok ? res.json.object() : QJsonObject{};
    const auto write = doc.value("write").toString();
    QStringList reads;
    for (const auto& id : doc.value("read").toArray()) reads << id.toString();
    write_target_.clear();
    for (const auto& value : doc.value("worktrees").toArray()) {
      if (value.toObject().value("id").toString() == write) write_target_ = write;
    }
    update_checkout_title();
    status_server_pill_->setToolTip(write_target_.isEmpty()
        ? tr("Server worktrees unavailable")
        : tr("Reading %1\nWriting %2").arg(reads.join(", "), write_target_));
  });
}

void MainWindow::refresh_run_history() {
  auto* menu = run_history_btn_->menu();
  const int generation = ++history_generation_;
  menu->clear();
  menu->addAction(control_online_ ? tr("Loading run history…") : tr("Control server offline"))->setEnabled(false);
  if (!api_ || !control_online_) return;
  // The server verifies its transition log for each request. Read it only on demand.
  ApiRequest request;
  request.path = "/workbench/runs/transitions?limit=25";
  request.timeout_ms = 10000;
  api_->send(request, this, [this, generation, origin = api_->base_url().origin](const ApiResponse& res) {
    if (generation != history_generation_ || !control_online_ || api_->base_url().origin != origin) return;
    auto* history = run_history_btn_->menu();
    history->clear();
    const auto doc = res.json.object();
    if (!res.ok || !doc.value("records").isArray()) {
      history->addAction(tr("Run history unavailable"))->setEnabled(false);
      return;
    }
    if (!doc.value("ok").toBool()) {
      history->addAction(tr("The server could not verify this history"))->setEnabled(false);
    }
    const auto rows = doc.value("records").toArray();
    if (rows.isEmpty()) history->addAction(tr("No Workbench transitions yet"))->setEnabled(false);
    for (auto index = rows.size(); index > 0; --index) {
      const auto record = rows.at(index - 1).toObject();
      const auto at = QDateTime::fromSecsSinceEpoch(static_cast<qint64>(record["at"].toDouble()));
      const auto name = record["meta"].toObject()["name"].toString(record["entity"].toString());
      const auto refused = record["kind"].toString() == "refused" ? tr("Refused · ") : QString();
      QString line = tr("%1 · %2%3 · %4 → %5").arg(at.toString("MMM d HH:mm:ss"), refused, name,
                                                   record["from"].toString(tr("new")), record["to"].toString());
      auto* action = history->addAction(line.replace("&", "&&"));
      action->setData(record["entity"].toString());
      history->setToolTipsVisible(true);
      action->setToolTip(tr("Copy run ID"));
      connect(action, &QAction::triggered, this, [action] {
        QApplication::clipboard()->setText(action->data().toString());
      });
    }
  });
}

void MainWindow::refresh_status_bar() {
  if (!api_ || !control_online_) return;
  refresh_worktrees();
  if (pipeline_strip_) pipeline_strip_->refresh();
  api_->get_json("/research/gpu-lock", this, [this](const ApiResponse& res) {
    if (res.ok) {
      parse_gpu_lock_summary(res.raw_body.toStdString(), status_bar_state_);
      update_status_bar_pills();
    }
  });
  api_->get_json("/workbench/runs", this, [this](const ApiResponse& res) {
    if (res.ok) {
      ingest_status_payloads("", res.raw_body.toStdString(), "");
      // The same reply feeds the job strip: one request for the runs, not two.
      if (pipeline_strip_) pipeline_strip_->apply_workbench_runs_json(res.raw_body.toStdString());
    }
  });
  api_->get_json("/bus/claims", this, [this](const ApiResponse& res) {
    status_bus_pill_->setVisible(res.status != 403);  // no count for a role without the bus
    if (res.ok) {
      parse_bus_claims_summary(res.raw_body.toStdString(), status_bar_state_);
      update_status_bar_pills();
    }
  });
  api_->get_json("/bus/questions", this, [this](const ApiResponse& res) {
    if (!res.ok) return;
    json_lite::Value root;
    if (!json_lite::parse(res.raw_body.toStdString(), root)) return;
    bus::QuestionsReport qrep;
    if (!bus::parse_questions_report(root, qrep)) return;
    const int waiting = bus::waiting_on_cross_count(qrep);
    const bus::Question* newest = bus::newest_waiting_question(qrep);
    const int64_t oldest_age_mins = bus::oldest_waiting_age_minutes(
        qrep, static_cast<int64_t>(QDateTime::currentSecsSinceEpoch()));
    set_questions_waiting_count(
        waiting,
        newest ? QString::fromStdString(newest->id) : QString(),
        newest ? QString::fromStdString(newest->title) : QString(),
        newest ? QString::fromStdString(newest->from) : QString(),
        oldest_age_mins);
  });
  api_->get_json("/ca/reminders/status", this, [this](const ApiResponse& res) {
    if (res.ok && parse_reminder_status(res.raw_body.toStdString(), reminder_status_)) {
      update_status_bar_pills();
    }
  });
}

void MainWindow::push_notification(const JobNotification& note) {
  if (!toast_overlay_ || !toast_title_label_ || !toast_detail_label_) return;
  toast_target_screen_ = note.target_screen;
  toast_job_ = QString::fromStdString(note.job_id);
  toast_title_label_->setText(QString::fromStdString(note.title));
  toast_detail_label_->setText(QString::fromStdString(note.detail));
  const char* sev = note.severity == NotificationSeverity::Error
                        ? "error"
                        : (note.severity == NotificationSeverity::Success ? "ok" : "info");
  toast_overlay_->setProperty("toastSeverity", QString::fromLatin1(sev));
  if (QStyle* s = toast_overlay_->style()) {
    s->unpolish(toast_overlay_);
    s->polish(toast_overlay_);
  }
  toast_overlay_->show();
  place_toast_overlay();
  if (toast_timer_) toast_timer_->start();
  if (footer_status_) footer_status_->setText(QString::fromStdString(note.title));
}

void MainWindow::dismiss_notification() {
  if (toast_timer_) toast_timer_->stop();
  if (toast_overlay_) toast_overlay_->hide();
}

bool MainWindow::notification_visible() const {
  return toast_overlay_ != nullptr && !toast_overlay_->isHidden();
}

QString MainWindow::notification_text() const {
  return toast_title_label_ ? toast_title_label_->text() : QString();
}

QString MainWindow::status_gpu_pill_text() const {
  return status_gpu_pill_ ? status_gpu_pill_->text() : QString();
}

QString MainWindow::status_jobs_pill_text() const {
  return status_jobs_pill_ ? status_jobs_pill_->text() : QString();
}

QString MainWindow::status_bus_pill_text() const {
  return status_bus_pill_ ? status_bus_pill_->text() : QString();
}


}  // namespace rp::dashboard
