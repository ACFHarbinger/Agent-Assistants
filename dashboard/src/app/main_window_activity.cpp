#include "app/main_window.hpp"

#include <QApplication>

#include <algorithm>

#include "screens/bus/bus_screen.hpp"
#include "screens/ca_overview/ca_overview_screen.hpp"
#include "screens/tasks/register.hpp"
#include "screens/tasks/tasks_screen.hpp"
#include "ui/theme/density_style.hpp"

namespace rp::dashboard {

void MainWindow::open_timeline_drawer(const QString& focus_id,
                                      const QString& title,
                                      const QString& summary,
                                      const QString& provenance_tag) {
  timeline_drawer_focus_id_ = focus_id;
  if (timeline_drawer_title_) {
    timeline_drawer_title_->setText(title.isEmpty() ? focus_id : title);
  }
  if (timeline_drawer_provenance_) {
    timeline_drawer_provenance_->setText(
        QStringLiteral("Provenance: %1").arg(provenance_tag.isEmpty() ? QStringLiteral("UNKNOWN")
                                                                      : provenance_tag));
  }
  if (timeline_drawer_summary_) {
    timeline_drawer_summary_->setText(summary);
  }
  if (inspector_drawer_) {
    inspector_drawer_->open_tab(ui::InspectorDrawer::DrawerTab::Timeline);
  }
}

void MainWindow::set_questions_waiting_count(int count,
                                             const QString& newest_id,
                                             const QString& newest_title,
                                             const QString& newest_from,
                                             int64_t oldest_age_minutes) {
  const int clamped = std::max(0, count);
  const bool is_new_question =
      clamped > 0 && !newest_id.isEmpty() && newest_id != last_notified_question_id_;
  const bool count_changed = (questions_waiting_count_ != clamped);
  questions_waiting_count_ = clamped;
  oldest_waiting_question_age_minutes_ = (clamped > 0) ? oldest_age_minutes : -1;
  if (!newest_id.isEmpty()) {
    newest_question_id_ = newest_id;
  } else if (clamped == 0) {
    newest_question_id_.clear();
  }
  update_questions_nav_badge();

  if (questions_header_btn_) {
    if (clamped > 0) {
      questions_header_btn_->setText(
          QStringLiteral("Questions (%1)").arg(clamped));
      questions_header_btn_->show();
    } else {
      questions_header_btn_->hide();
    }
  }

  if (auto it = screens_.find("ca-overview"); it != screens_.end() && it->second) {
    if (auto* ov = dynamic_cast<ca_overview_ops::CaOverviewScreen*>(it->second.get())) {
      ov->set_waiting_questions_count(clamped, oldest_waiting_question_age_minutes_);
    }
  }

  if (count_changed) {
    if (auto it = screens_.find("bus"); it != screens_.end() && it->second) {
      if (auto* bs = dynamic_cast<bus::BusScreen*>(it->second.get())) {
        bs->refresh_from_push();
      }
    }
  }

  if (is_new_question) {
    last_notified_question_id_ = newest_id;
    JobNotification note;
    note.severity = NotificationSeverity::Info;
    note.target_screen = "bus";
    note.title = "Question waiting on Cross";
    const QString from_part = newest_from.isEmpty() ? QStringLiteral("agent") : newest_from;
    const QString title_part =
        newest_title.isEmpty() ? newest_id : newest_title;
    note.detail = QStringLiteral("%1: %2").arg(from_part, title_part).toStdString();
    push_notification(note);
  }
}

void MainWindow::open_next_waiting_question() {
  NavigationRequest req;
  req.screen_id = "bus";
  req.params["tab"] = "questions";
  if (!newest_question_id_.isEmpty()) {
    req.params["question_id"] = newest_question_id_.toStdString();
  }
  navigate_to(req);
  if (auto* bs = dynamic_cast<bus::BusScreen*>(screen_by_id("bus"))) {
    bs->focus_questions_tab(newest_question_id_);
  }
}

void MainWindow::set_tasks_unread_count(int unread) {
  const int clamped = std::max(0, unread);
  if (tasks_unread_count_ == clamped) {
    update_tasks_nav_badge();
    return;
  }
  tasks_unread_count_ = clamped;
  update_tasks_nav_badge();
}

void MainWindow::refresh_tasks_unread() {
  if (!api_ || tasks_unread_in_flight_) return;
  tasks_unread_in_flight_ = true;
  api_->get_json("/tasks", this, [this](const ApiResponse& res) {
    tasks_unread_in_flight_ = false;
    auto show_unread_error = [this](const QString& detail) {
      const QString msg = detail.isEmpty() ? QStringLiteral("Could not refresh unread tasks")
                                           : QStringLiteral("Could not refresh unread tasks: %1").arg(detail);
      tasks_unread_error_ = msg;
      if (footer_status_) footer_status_->setText(msg);
      if (task_tray_ && task_tray_->header_button()) task_tray_->header_button()->setToolTip(msg);
    };
    if (!res.ok || !res.json.isObject()) {
      QString detail = res.error;
      if (detail.isEmpty()) detail = res.transport_error;
      if (res.timed_out) {
        detail = detail.isEmpty() ? QStringLiteral("timed out")
                                  : QStringLiteral("timed out: %1").arg(detail);
      }
      show_unread_error(detail);
      return;
    }
    tasks::TaskList list;
    const bool parsed = tasks::parse_task_list_json(res.raw_body.toStdString(), list);
    set_tasks_unread_count(res.json.object().value("unread").toInt(0));
    if (task_tray_ && parsed) {
      task_tray_->set_task_list(list);
      place_task_tray();
    }
    if (!parsed) {
      show_unread_error(QStringLiteral("unreadable reply"));
      return;
    }
    if (!tasks_unread_error_.isEmpty() && footer_status_ && footer_status_->text() == tasks_unread_error_) {
      footer_status_->setText(QStringLiteral("Control server online"));
    }
    tasks_unread_error_.clear();
    if (task_tray_ && task_tray_->header_button()) task_tray_->header_button()->setToolTip(QString());
  });
}

void MainWindow::set_header_account_badge(QWidget* badge) {
  if (!header_account_slot_ || !header_account_slot_layout_) return;
  while (QLayoutItem* item = header_account_slot_layout_->takeAt(0)) {
    if (QWidget* w = item->widget()) {
      if (w != badge) {
        w->setParent(nullptr);
        w->deleteLater();
      }
    }
    delete item;
  }
  if (badge) {
    badge->setParent(header_account_slot_);
    header_account_slot_layout_->addWidget(badge);
    badge->show();
    header_account_slot_->show();
  } else {
    header_account_slot_->hide();
  }
  place_task_tray();
}

void MainWindow::place_task_tray() {
  if (!task_tray_ || !stack_) return;
  int top = stack_->mapTo(task_tray_->parentWidget(), QPoint()).y() + 8;
  if (header_bar_) {
    top = std::max(top, header_bar_->geometry().bottom() + 9);
  }
  if (offline_banner_ && offline_banner_->isVisible()) {
    top = std::max(top, offline_banner_->geometry().bottom() + 9);
  }
  task_tray_->reposition(top);
}

void MainWindow::place_toast_overlay() {
  if (!toast_overlay_ || !stack_ || !toast_overlay_->isVisible()) return;
  QWidget* parent_w = toast_overlay_->parentWidget();
  if (!parent_w) return;
  toast_overlay_->adjustSize();
  const int w = std::clamp(toast_overlay_->sizeHint().width(), 280, std::max(280, parent_w->width() - 32));
  const int h = toast_overlay_->sizeHint().height();
  const int x = std::max(12, parent_w->width() - w - 16);
  const int y = std::max(12, parent_w->height() - h - 14);
  toast_overlay_->setGeometry(x, y, w, h);
  toast_overlay_->raise();
}

bool MainWindow::eventFilter(QObject* watched, QEvent* event) {
  if ((watched == stack_ || watched == header_bar_) &&
      (event->type() == QEvent::Resize || event->type() == QEvent::Move ||
       event->type() == QEvent::Show || event->type() == QEvent::LayoutRequest)) {
    place_task_tray();
    place_toast_overlay();
  }
  return QMainWindow::eventFilter(watched, event);
}

void MainWindow::changeEvent(QEvent* event) {
  QMainWindow::changeEvent(event);
  // KDE gives the application another style when the person picks one in System Settings, and the
  // density goes with the old one. Later, not now: Qt is still handing the new style out.
  if (event->type() == QEvent::StyleChange && !ui::has_density_style())
    QMetaObject::invokeMethod(this, [] { ui::install_density_style(); }, Qt::QueuedConnection);
}

bool MainWindow::handle_escape_for_widget(QWidget* target) {
  if (!target || target->window() != this) return false;
  if (QApplication::activeModalWidget() != nullptr ||
      QApplication::activePopupWidget() != nullptr) {
    return false;
  }
  if (nav_filter_ && target == nav_filter_ && !nav_filter_->text().isEmpty()) {
    nav_filter_->clear();
    return true;
  }
  if (notification_visible()) {
    dismiss_notification();
    return true;
  }
  if (task_tray_ && task_tray_->panel_shown() && !task_tray_->is_collapsed()) {
    task_tray_->set_collapsed(true);
    return true;
  }
  return false;
}

void MainWindow::keyPressEvent(QKeyEvent* event) {
  if (event->key() == Qt::Key_Escape && handle_escape_for_widget(this)) {
    event->accept();
    return;
  }
  QMainWindow::keyPressEvent(event);
}


}  // namespace rp::dashboard
