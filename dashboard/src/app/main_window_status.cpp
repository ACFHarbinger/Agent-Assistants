#include "app/main_window.hpp"

#include <QDateTime>
#include <QJsonObject>
#include <QStyle>

#include <cmath>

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
  if (!control_online_ && !is_offline_banner_visible()) {
    health_pill_->setText("Control: checking...");
  }
  api_->check_health([this](const ApiResponse& res) {
    health_check_in_flight_ = false;
    const bool is_dashboard_health =
        res.ok && res.status == 200 && ca::is_control_health(res.raw_body.toStdString());
    if (is_dashboard_health) {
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

void MainWindow::apply_theme_options(const ThemeOptions& options, bool persist) {
  const ThemeOptions clean = normalize_theme_options(options);
  theme_options_ = clean;
  current_theme_ = clean.theme_id;
  font_scale_ = clean.font_scale;
  // Painted widgets read the palette from this; set it before the restyle repaints them.
  setProperty("theme_id", QString::fromStdString(clean.theme_id));
  setStyleSheet(QString::fromStdString(stylesheet_for_theme(clean)));
  update_tasks_nav_badge();
  update_questions_nav_badge();
  update_status_bar_pills();
  if (theme_box_) {
    const int idx = theme_box_->findData(QString::fromStdString(clean.theme_id));
    if (idx >= 0 && theme_box_->currentIndex() != idx) {
      theme_box_->blockSignals(true);
      theme_box_->setCurrentIndex(idx);
      theme_box_->blockSignals(false);
    }
  }
  if (theme_studio_ && theme_studio_->current_options() != clean) {
    theme_studio_->set_options(clean, false, false);
  }
  if (persist) ui::ThemeStudioWidget::save_options(clean);
  if (persist && settings_) {
    settings_->set_string("ui.theme", clean.theme_id);
    settings_->set_string("ui.font_scale", std::to_string(clean.font_scale));
    settings_->save();
  }
  place_task_tray();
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
    if (!notes.empty()) push_notification(notes.back());
  }
  if (!bus_json.empty()) parse_bus_claims_summary(bus_json, status_bar_state_);
  update_status_bar_pills();
}

void MainWindow::refresh_status_bar() {
  if (!api_ || !control_online_) return;
  api_->get_json("/research/gpu-lock", [this](const ApiResponse& res) {
    if (res.ok) {
      parse_gpu_lock_summary(res.raw_body.toStdString(), status_bar_state_);
      update_status_bar_pills();
    }
  });
  api_->get_json("/workbench/runs", [this](const ApiResponse& res) {
    if (res.ok) {
      ingest_status_payloads("", res.raw_body.toStdString(), "");
    }
  });
  api_->get_json("/bus/claims", [this](const ApiResponse& res) {
    status_bus_pill_->setVisible(res.status != 403);  // no count for a role without the bus
    if (res.ok) {
      parse_bus_claims_summary(res.raw_body.toStdString(), status_bar_state_);
      update_status_bar_pills();
    }
  });
  api_->get_json("/bus/questions", [this](const ApiResponse& res) {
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
  api_->get_json("/ca/reminders/status", [this](const ApiResponse& res) {
    if (res.ok && parse_reminder_status(res.raw_body.toStdString(), reminder_status_)) {
      update_status_bar_pills();
    }
  });
}

void MainWindow::push_notification(const JobNotification& note) {
  if (!toast_overlay_ || !toast_title_label_ || !toast_detail_label_) return;
  toast_target_screen_ = note.target_screen;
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
