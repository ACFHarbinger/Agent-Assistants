#pragma once

// Floating "open tasks" dropdown shown over every dashboard screen.
//
// The toggle button ("▾ Tasks · 1 in progress · 6 waiting") can live in the
// window's header bar (see move_header_to()); clicking it drops the panel down
// over the top-right of the content area or rolls it up, so a collapsed tray
// covers nothing. The panel lists open overseer tasks (in progress
// first, then waiting) with the steps each one still needs: the note's ask-block
// questions with a check mark once answered, or the description when the task has
// no note. Clicking a task opens it on the Tasks screen.

#include <QFrame>
#include <QString>

#include "screens/tasks/tasks_model.hpp"

class QLabel;
class QLayout;
class QPushButton;
class QScrollArea;
class QVBoxLayout;

namespace rp::dashboard {

class TaskTrayWidget : public QFrame {
  Q_OBJECT

 public:
  explicit TaskTrayWidget(QWidget* parent = nullptr);

  void set_task_list(const tasks::TaskList& list);

  bool is_collapsed() const { return collapsed_; }
  void set_collapsed(bool collapsed);
  void toggle_collapsed() { set_collapsed(!collapsed_); }

  // Test/inspection helpers.
  QString header_text() const;
  int in_progress_count() const { return in_progress_; }
  int waiting_count() const { return waiting_; }
  int row_count() const { return row_count_; }
  int answered_step_count() const { return answered_steps_; }
  int step_count() const { return steps_; }
  // Whether the drop-down panel should be on screen (expanded with open tasks).
  bool panel_shown() const;
  // The toggle. It starts inside the tray; move_header_to() puts it in the window's header bar.
  QPushButton* header_button() const { return header_btn_; }
  // Moves the toggle into `bar`. A tray that keeps its toggle always shows; one whose toggle
  // is elsewhere shows only while it is expanded and has a task to list, so whether it shows
  // is decided again here and not left until the next task list arrives.
  void move_header_to(QLayout* bar);
  QPushButton* close_button() const { return close_btn_; }
  QPushButton* footer_button() const { return footer_btn_; }

  // Repositions the tray inside its parent: top-right, `top` px from the top.
  void reposition(int top);

 signals:
  void collapsed_changed(bool collapsed);
  void task_activated(const QString& task_id);
  void open_all_tasks_requested();

 private:
  void rebuild();
  void update_header();
  void apply_visibility();
  QWidget* make_row(const tasks::Task& task, QWidget* parent);

  tasks::TaskList list_;
  bool collapsed_ = true;
  bool header_moved_ = false;  // the toggle was given to a bar of the window
  int in_progress_ = 0;
  int waiting_ = 0;
  int row_count_ = 0;
  int steps_ = 0;
  int answered_steps_ = 0;
  int top_ = 8;

  QPushButton* header_btn_ = nullptr;
  QWidget* panel_header_ = nullptr;
  QPushButton* close_btn_ = nullptr;
  QScrollArea* scroll_ = nullptr;
  QWidget* body_ = nullptr;
  QVBoxLayout* body_layout_ = nullptr;
  QPushButton* footer_btn_ = nullptr;
};

}  // namespace rp::dashboard
