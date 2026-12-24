#include "tasks_screen.hpp"

#include <QScrollBar>
#include <QButtonGroup>
#include <QCheckBox>
#include <QDialog>
#include <QKeyEvent>
#include <QLabel>
#include <QMouseEvent>
#include <QPixmap>
#include <QRegularExpression>
#include <QScreen>
#include <QVBoxLayout>
#include <QClipboard>
#include <QFrame>
#include <QGroupBox>
#include <QGuiApplication>
#include <QHBoxLayout>
#include <QKeySequence>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QRadioButton>
#include <QSet>
#include <QShortcut>
#include <QTextBrowser>
#include <QTimer>
#include <QUrl>

#include <algorithm>
#include <set>

#include "core/json/json_lite.hpp"

#include "tasks_screen_detail.hpp"

namespace rp::dashboard::tasks {

void NoteReaderWidget::update_footer() {
  if (!task_.doc.has_value() || task_.doc->questions.empty()) {
    progress_badge_->setText("Note only (0 questions)");
    missing_label_->hide();
    copy_btn_->hide();
    submit_btn_->hide();
    edit_btn_->hide();
    return;
  }
  const int answered = count_answered(*task_.doc, values_);
  const int total = static_cast<int>(task_.doc->questions.size());
  const auto missing = missing_required_ids(*task_.doc, values_);

  progress_badge_->setText(QString("%1 of %2 answered").arg(answered).arg(total));
  if (!missing.empty()) {
    missing_label_->setText(QString("%1 required left").arg(missing.size()));
    missing_label_->show();
  } else {
    missing_label_->hide();
  }

  const bool locked = is_submitted_locked();
  copy_btn_->show();
  edit_btn_->setVisible(locked);
  submit_btn_->setVisible(!locked);
  submit_btn_->setEnabled(missing.empty());
}

// ===========================================================================
// TasksWidget
// ===========================================================================

TasksWidget::TasksWidget(QWidget* parent) : QWidget(parent), images_(new TaskImageLoader(this)) {
  build_ui();
  rebuild_cards();
}

void TasksWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  root->setContentsMargins(10, 10, 10, 10);
  root->setSpacing(8);

  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  root->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  auto* header = new QHBoxLayout();
  auto* title = new QLabel("<b>Tasks</b>", this);
  summary_badge_ = new QLabel("0 pending · 0 open · 0 unread", this);
  summary_badge_->setObjectName("mutedLabel");
  reload_btn_ = new QPushButton("Reload", this);
  reload_btn_->setToolTip("Reload tasks (F5)");
  mark_all_read_btn_ = new QPushButton("Mark all read", this);
  mark_all_read_btn_->hide();

  header->addWidget(title);
  header->addWidget(summary_badge_);
  header->addStretch(1);
  header->addWidget(mark_all_read_btn_);
  header->addWidget(reload_btn_);
  root->addLayout(header);

  auto* subtitle = new QLabel(
      "Agents file these when they need your decision or review. Expand note tasks to answer "
      "inline ask blocks and submit directly.",
      this);
  subtitle->setWordWrap(true);
  subtitle->setObjectName("mutedLabel");
  root->addWidget(subtitle);

  auto* filter_row = new QHBoxLayout();
  status_filter_combo_ = new QComboBox(this);
  status_filter_combo_->addItem("All statuses", "all");
  status_filter_combo_->addItem("Pending", "pending");
  status_filter_combo_->addItem("In progress", "in_progress");
  status_filter_combo_->addItem("Done", "done");
  status_filter_combo_->addItem("Rejected", "rejected");
  unread_only_check_ = new QCheckBox("Unread only", this);
  search_edit_ = new QLineEdit(this);
  search_edit_->setClearButtonEnabled(true);
  search_edit_->setPlaceholderText("Filter tasks by title, agent, or location…");
  sort_combo_ = new QComboBox(this);
  sort_combo_->addItem("Newest first", "newest");
  sort_combo_->addItem("Oldest first", "oldest");
  sort_combo_->addItem("Title (A–Z)", "title_asc");
  filter_row->addWidget(new QLabel("Status:", this));
  filter_row->addWidget(status_filter_combo_);
  filter_row->addWidget(unread_only_check_);
  filter_row->addWidget(search_edit_, 1);
  filter_row->addWidget(new QLabel("Sort:", this));
  filter_row->addWidget(sort_combo_);
  root->addLayout(filter_row);

  auto* filter_meta_row = new QHBoxLayout();
  filter_count_label_ = new QLabel("Showing 0 of 0 tasks", this);
  filter_count_label_->setObjectName("mutedLabel");
  reset_filters_btn_ = new QPushButton("Reset filters", this);
  reset_filters_btn_->hide();
  filter_meta_row->addWidget(filter_count_label_);
  filter_meta_row->addWidget(reset_filters_btn_);
  filter_meta_row->addStretch(1);
  root->addLayout(filter_meta_row);

  restoring_layout_ = true;
  {
    using rp::dashboard::common::LayoutStore;
    const QString saved_st = LayoutStore::load_filter_string("tasks", "status", "all");
    if (int idx = status_filter_combo_->findData(saved_st); idx >= 0) {
      status_filter_combo_->setCurrentIndex(idx);
    }
    unread_only_check_->setChecked(LayoutStore::load_filter_bool("tasks", "unread_only", false));
    search_edit_->setText(LayoutStore::load_filter_string("tasks", "search", ""));
    const QString saved_sort = LayoutStore::load_sort_string("tasks", "order", "newest");
    if (int idx = sort_combo_->findData(saved_sort); idx >= 0) {
      sort_combo_->setCurrentIndex(idx);
    }
  }
  restoring_layout_ = false;

  error_label_ = new QLabel(this);
  error_label_->setStyleSheet("color: #eb3b5a;");
  error_label_->setWordWrap(true);
  error_label_->hide();
  root->addWidget(error_label_);

  scroll_ = new QScrollArea(this);
  scroll_->setWidgetResizable(true);
  scroll_->setFrameShape(QFrame::NoFrame);
  cards_host_ = new QWidget(scroll_);
  cards_layout_ = new QVBoxLayout(cards_host_);
  cards_layout_->setContentsMargins(0, 0, 0, 0);
  cards_layout_->setSpacing(10);
  scroll_->setWidget(cards_host_);
  root->addWidget(scroll_, 1);
  // Open notes can grow when their pictures finish decoding. Wait until
  // QScrollArea has placed the cards at the new viewport width.
  connect(scroll_->verticalScrollBar(), &QScrollBar::rangeChanged, this,
          &TasksWidget::restore_place, Qt::QueuedConnection);

  auto* reload_sc = new QShortcut(QKeySequence(Qt::Key_F5), this);
  reload_sc->setContext(Qt::WidgetWithChildrenShortcut);
  connect(reload_sc, &QShortcut::activated, this, &TasksWidget::reload);

  connect(reload_btn_, &QPushButton::clicked, this, &TasksWidget::reload);
  connect(mark_all_read_btn_, &QPushButton::clicked, this, &TasksWidget::mark_all_read);
  connect(reset_filters_btn_, &QPushButton::clicked, this, &TasksWidget::reset_filters);
  connect(status_filter_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
    if (!restoring_layout_) {
      rp::dashboard::common::LayoutStore::save_filter_string(
          "tasks", "status", status_filter_combo_->currentData().toString());
    }
    rebuild_cards(false);
  });
  connect(unread_only_check_, &QCheckBox::toggled, this, [this](bool on) {
    if (!restoring_layout_) {
      rp::dashboard::common::LayoutStore::save_filter_bool("tasks", "unread_only", on);
    }
    rebuild_cards(false);
  });
  connect(search_edit_, &QLineEdit::textChanged, this, [this](const QString& text) {
    if (!restoring_layout_) {
      rp::dashboard::common::LayoutStore::save_filter_string("tasks", "search", text);
    }
    rebuild_cards(false);
  });
  connect(sort_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
    if (!restoring_layout_) {
      rp::dashboard::common::LayoutStore::save_sort_string(
          "tasks", "order", sort_combo_->currentData().toString());
    }
    rebuild_cards(false);
  });
}

void TasksWidget::restore_place() {
  if (!scroll_anchor_) return;
  auto* bar = scroll_->verticalScrollBar();
  if (bar->value() != std::min(expected_scroll_, bar->maximum())) {
    // A scroll since the redraw always wins over a late decode.
    scroll_anchor_.clear();
    return;
  }
  // An image placeholder can shrink the entire list to the height of the
  // viewport. Keep the requested offset, but compare against Qt's actual
  // (possibly clamped) value the next time a preview expands the range.
  bar->setValue(scroll_anchor_->mapTo(cards_host_, QPoint()).y() + anchor_offset_);
  expected_scroll_ = bar->value();
}

void TasksWidget::set_navigate_callback(std::function<void(const std::string&)> cb) {
  navigate_cb_ = std::move(cb);
}

void TasksWidget::set_status_callback(std::function<void(const std::string&)> cb) {
  status_cb_ = std::move(cb);
}

void TasksWidget::set_open_task_id(const std::string& task_id) {
  open_id_ = task_id;
  if (!task_id.empty()) {
    open_notes_[task_id] = true;
  }
  rebuild_cards(false);
}

void TasksWidget::set_task_list(const TaskList& list) {
  list_ = list;
  error_label_->hide();
  rebuild_cards();
  emit tasks_loaded(static_cast<int>(list_.tasks.size()), list_.pending, list_.unread);
}

NoteReaderWidget* TasksWidget::open_note_reader(const std::string& task_id) const {
  auto it = note_readers_.find(task_id);
  return it != note_readers_.end() ? it->second : nullptr;
}

bool TasksWidget::is_note_open(const Task& task) const {
  if (auto it = open_notes_.find(task.id); it != open_notes_.end()) {
    return it->second;
  }
  return !open_id_.empty() && task.id == open_id_;
}

void TasksWidget::reload() {
  error_label_->hide();
  status_strip_->set_loading(QStringLiteral("Loading tasks…"));
  const auto serial = ++latest_reload_;
  api_.get("/tasks", [this, serial](const rp::dashboard::ApiResponse& reply) {
    // A slow manual refresh can finish after a post-action refresh.
    if (serial != latest_reload_) return;
    status_strip_->settle();
    const QByteArray& body = reply.raw_body;
    const int status = reply.status;
    if (reply.ok) {
      TaskList parsed;
      std::string err;
      if (parse_task_list_json(std::string_view(body.constData(), body.size()), parsed, &err)) {
        set_task_list(parsed);
      } else {
        error_label_->setText(QString::fromStdString(err));
        error_label_->show();
        emit error_occurred(QString::fromStdString(err));
      }
    } else {
      const QString msg = reply.error;
      error_label_->setText(msg);
      error_label_->show();
      // Connection-level failures and 5xx paint the strip; plain 4xx stays a
      // local notice only (#252).
      if (status == 0 || status >= 500) {
        status_strip_->set_error(msg);
      }
      emit error_occurred(msg);
    }
  });
}

void TasksWidget::patch_task(const Task& task,
                             std::optional<TaskStatus> status,
                             const std::string& note,
                             std::optional<bool> read) {
  error_label_->hide();
  const std::string payload = build_patch_task_payload(status, note, read);
  const QString path = QString("/tasks/%1").arg(QString::fromStdString(task.id));
  rp::dashboard::ApiRequest request;
  request.verb = "PATCH";
  request.path = path;
  request.body = QByteArray::fromStdString(payload);
  request.content_type = "application/json";
  const std::string tid = task.id;
  api_.send(request, [this, tid](const rp::dashboard::ApiResponse& reply) {
    if (reply.ok) {
      note_drafts_.erase(tid);
      if (status_cb_) status_cb_("Task updated.");
      reload();
    } else {
      const QString msg = reply.error;
      error_label_->setText(msg);
      error_label_->show();
      emit error_occurred(msg);
    }
  });
}

void TasksWidget::mark_all_read() {
  error_label_->hide();
  api_.post("/tasks/read", QByteArray("{}"), [this](const rp::dashboard::ApiResponse& reply) {
    if (reply.ok) {
      reload();
    } else {
      const QString msg = reply.error;
      error_label_->setText(msg);
      error_label_->show();
    }
  });
}

void TasksWidget::handle_go(const Task& task) {
  if (task.is_unread()) {
    patch_task(task, std::nullopt, "", true);
  }
  if (task.doc.has_value()) {
    open_notes_[task.id] = true;
    rebuild_cards();
    return;
  }
  if (!task.link.empty()) {
    if (navigate_cb_) navigate_cb_(task.link);
    emit navigate_requested(QString::fromStdString(task.link));
  }
}

}  // namespace rp::dashboard::tasks
