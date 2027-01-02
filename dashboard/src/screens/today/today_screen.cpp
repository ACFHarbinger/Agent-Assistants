#include "today_screen.hpp"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPushButton>
#include <QStringList>
#include <QTableWidget>
#include <QTableWidgetItem>
#include <QVBoxLayout>

#include "ui/frame/screen_status_strip.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::today {

TodayWidget::TodayWidget(QWidget* parent) : QWidget(parent) {
  setObjectName("todayWidget");
  build_ui();
  apply_today({});
}

void TodayWidget::set_api(ApiClient* api) { api_ = api; }

void TodayWidget::build_ui() {
  auto* root = new QVBoxLayout(this);
  ui::theme_gaps(this, root, "space_md", {"space_md"});

  status_strip_ = new common::ScreenStatusStrip(this);
  connect(status_strip_, &common::ScreenStatusStrip::retry_clicked, this, [this] { reload(); });
  root->addWidget(status_strip_);

  auto* header = new QHBoxLayout;
  auto* heading = new QLabel(tr("Today"), this);
  heading->setObjectName("todayTitle");
  ui::set_text_role(heading, "title");
  header->addWidget(heading);
  day_label_ = new QLabel(this);
  day_label_->setObjectName("todayDayLabel");
  header->addWidget(day_label_);
  header->addStretch(1);
  auto* reload_btn = new QPushButton(tr("Reload"), this);
  reload_btn->setObjectName("todayReload");
  connect(reload_btn, &QPushButton::clicked, this, [this] { reload(); });
  header->addWidget(reload_btn);
  root->addLayout(header);

  auto* habits_title = new QLabel(tr("Habits"), this);
  ui::set_text_role(habits_title, "subtitle");
  root->addWidget(habits_title);
  habits_box_ = new QWidget(this);
  habits_box_->setObjectName("todayHabits");
  auto* habits_layout = new QHBoxLayout(habits_box_);
  habits_layout->setContentsMargins(0, 0, 0, 0);
  root->addWidget(habits_box_);

  auto* week_title = new QLabel(tr("This week"), this);
  ui::set_text_role(week_title, "subtitle");
  root->addWidget(week_title);
  week_label_ = new QLabel(this);
  week_label_->setObjectName("todayWeekLabel");
  root->addWidget(week_label_);
  week_table_ = new QTableWidget(this);
  week_table_->setObjectName("todayWeekTable");
  week_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  week_table_->setSelectionMode(QAbstractItemView::NoSelection);
  week_table_->verticalHeader()->setVisible(true);
  week_table_->horizontalHeader()->setStretchLastSection(true);
  week_table_->setMaximumHeight(180);
  root->addWidget(week_table_);

  auto* hours_title = new QLabel(tr("Hands-on hours"), this);
  ui::set_text_role(hours_title, "subtitle");
  root->addWidget(hours_title);
  hours_label_ = new QLabel(this);
  hours_label_->setObjectName("todayHoursLabel");
  root->addWidget(hours_label_);
  hours_table_ = new QTableWidget(this);
  hours_table_->setObjectName("todayHoursTable");
  hours_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  hours_table_->setSelectionMode(QAbstractItemView::NoSelection);
  hours_table_->verticalHeader()->setVisible(true);
  hours_table_->horizontalHeader()->setStretchLastSection(true);
  hours_table_->setMaximumHeight(120);
  root->addWidget(hours_table_);

  auto* inbox_title = new QLabel(tr("Inbox"), this);
  ui::set_text_role(inbox_title, "subtitle");
  root->addWidget(inbox_title);
  auto* inbox_row = new QHBoxLayout;
  inbox_edit_ = new QLineEdit(this);
  inbox_edit_->setObjectName("todayInboxEdit");
  inbox_edit_->setPlaceholderText(tr("Capture a task"));
  inbox_btn_ = new QPushButton(tr("Capture"), this);
  inbox_btn_->setObjectName("todayInboxCapture");
  connect(inbox_btn_, &QPushButton::clicked, this, [this] {
    const std::string title = inbox_edit_->text().toStdString();
    std::string error;
    const std::string body = inbox_capture_body(title, &error);
    if (body.empty()) {
      show_status(QString::fromStdString(error), "error");
      return;
    }
    if (!api_) {
      capture_inbox_local(title);
      return;
    }
    post("/today/inbox", body);
  });
  inbox_row->addWidget(inbox_edit_, 1);
  inbox_row->addWidget(inbox_btn_);
  root->addLayout(inbox_row);
  inbox_list_ = new QListWidget(this);
  inbox_list_->setObjectName("todayInboxList");
  root->addWidget(inbox_list_);

  auto* tasks_title = new QLabel(tr("Work tasks"), this);
  ui::set_text_role(tasks_title, "subtitle");
  root->addWidget(tasks_title);
  task_list_ = new QListWidget(this);
  task_list_->setObjectName("todayTaskList");
  root->addWidget(task_list_);
  task_done_btn_ = new QPushButton(tr("Mark done"), this);
  task_done_btn_->setObjectName("todayTaskDone");
  connect(task_done_btn_, &QPushButton::clicked, this, [this] {
    const int row = task_list_->currentRow();
    if (row < 0 || row >= static_cast<int>(state_.tasks.size())) return;
    std::string error;
    const std::string body = task_status_body("done", &error);
    const std::string path = task_status_path(state_.tasks[static_cast<size_t>(row)].id);
    if (!api_) {
      state_.tasks[static_cast<size_t>(row)].status = "done";
      rebuild_lists();
      return;
    }
    post(path, body);
  });
  root->addWidget(task_done_btn_);

  auto* cards_title = new QLabel(tr("Recall cards due"), this);
  ui::set_text_role(cards_title, "subtitle");
  root->addWidget(cards_title);
  card_list_ = new QListWidget(this);
  card_list_->setObjectName("todayCardList");
  connect(card_list_, &QListWidget::currentRowChanged, this, [this](int row) {
    selected_card_ = row;
    front_revealed_ = false;
    show_selected_card();
  });
  root->addWidget(card_list_);
  card_front_ = new QLabel(this);
  card_front_->setObjectName("todayCardFront");
  card_front_->setWordWrap(true);
  root->addWidget(card_front_);
  card_back_ = new QLabel(this);
  card_back_->setObjectName("todayCardBack");
  card_back_->setWordWrap(true);
  root->addWidget(card_back_);

  auto* card_actions = new QHBoxLayout;
  show_front_btn_ = new QPushButton(tr("Show front"), this);
  show_front_btn_->setObjectName("todayShowFront");
  connect(show_front_btn_, &QPushButton::clicked, this, [this] { reveal_card_front(); });
  show_back_btn_ = new QPushButton(tr("Show back"), this);
  show_back_btn_->setObjectName("todayShowBack");
  connect(show_back_btn_, &QPushButton::clicked, this, [this] {
    if (selected_card_ < 0 || selected_card_ >= static_cast<int>(state_.cards.size())) return;
    card_back_->setText(QString::fromStdString(state_.cards[static_cast<size_t>(selected_card_)].back));
  });
  drill_fail_btn_ = new QPushButton(tr("Solver fail"), this);
  drill_fail_btn_->setObjectName("todayDrillFail");
  grade_again_btn_ = new QPushButton(tr("Again"), this);
  grade_again_btn_->setObjectName("todayGradeAgain");
  grade_hard_btn_ = new QPushButton(tr("Hard"), this);
  grade_hard_btn_->setObjectName("todayGradeHard");
  grade_good_btn_ = new QPushButton(tr("Good"), this);
  grade_good_btn_->setObjectName("todayGradeGood");
  grade_easy_btn_ = new QPushButton(tr("Easy"), this);
  grade_easy_btn_->setObjectName("todayGradeEasy");
  auto grade = [this](const std::string& solver, int rating) {
    if (selected_card_ < 0 || selected_card_ >= static_cast<int>(state_.cards.size())) return;
    const CardRow& card = state_.cards[static_cast<size_t>(selected_card_)];
    std::string error;
    const std::string body = card_grade_body(card.drill, solver, rating, &error);
    if (body.empty()) {
      show_status(QString::fromStdString(error), "error");
      return;
    }
    if (!api_) {
      show_status(tr("Graded locally"), "ok");
      return;
    }
    post(card_grade_path(card.id), body);
  };
  connect(drill_fail_btn_, &QPushButton::clicked, this, [grade] { grade("fail", 1); });
  connect(grade_again_btn_, &QPushButton::clicked, this, [grade] { grade("", 1); });
  connect(grade_hard_btn_, &QPushButton::clicked, this, [grade] { grade("pass", 2); });
  connect(grade_good_btn_, &QPushButton::clicked, this, [grade] { grade("pass", 3); });
  connect(grade_easy_btn_, &QPushButton::clicked, this, [grade] { grade("pass", 4); });
  card_actions->addWidget(show_front_btn_);
  card_actions->addWidget(show_back_btn_);
  card_actions->addWidget(drill_fail_btn_);
  card_actions->addWidget(grade_again_btn_);
  card_actions->addWidget(grade_hard_btn_);
  card_actions->addWidget(grade_good_btn_);
  card_actions->addWidget(grade_easy_btn_);
  root->addLayout(card_actions);

  status_label_ = new QLabel(this);
  status_label_->setObjectName("todayStatus");
  root->addWidget(status_label_);
}

QCheckBox* TodayWidget::habit_box(const std::string& id) const {
  return habits_box_->findChild<QCheckBox*>(QString("todayHabit-%1").arg(QString::fromStdString(id)));
}

void TodayWidget::apply_today(const TodayState& state) {
  state_ = state;
  const QString day = state_.day.empty() ? tr("No day loaded")
                                         : QString("%1 · %2 · starts %3")
                                               .arg(QString::fromStdString(state_.day),
                                                    QString::fromStdString(state_.timezone),
                                                    QString::fromStdString(state_.day_start));
  day_label_->setText(day);
  rebuild_habits();
  rebuild_week();
  rebuild_hours();
  rebuild_lists();
  selected_card_ = state_.cards.empty() ? -1 : 0;
  front_revealed_ = false;
  if (selected_card_ >= 0) card_list_->setCurrentRow(0);
  show_selected_card();
}

void TodayWidget::rebuild_habits() {
  auto* layout = qobject_cast<QHBoxLayout*>(habits_box_->layout());
  while (QLayoutItem* item = layout->takeAt(0)) {
    if (item->widget()) item->widget()->deleteLater();
    delete item;
  }
  for (const HabitRow& habit : state_.habits) {
    auto* box = new QCheckBox(QString::fromStdString(habit.title), habits_box_);
    box->setObjectName(QString("todayHabit-%1").arg(QString::fromStdString(habit.id)));
    box->setChecked(habit.done);
    const std::string id = habit.id;
    connect(box, &QCheckBox::toggled, this, [this, id](bool done) {
      if (!api_) {
        set_habit_local(id, done);
        return;
      }
      post(habit_checkin_path(id), habit_checkin_body(done));
    });
    layout->addWidget(box);
  }
  layout->addStretch(1);
}

void TodayWidget::rebuild_week() {
  if (state_.week.start.empty() || state_.week.days.empty()) {
    week_label_->setText(tr("No week loaded"));
    week_table_->clear();
    week_table_->setRowCount(0);
    week_table_->setColumnCount(0);
    return;
  }
  week_label_->setText(QString("%1 – %2")
                           .arg(QString::fromStdString(state_.week.start),
                                QString::fromStdString(state_.week.end)));
  const int cols = static_cast<int>(state_.week.days.size());
  week_table_->setColumnCount(cols);
  week_table_->setRowCount(static_cast<int>(state_.habits.size()));
  QStringList headers;
  for (const WeekDayRow& day : state_.week.days) {
    headers << QString::fromStdString(day.day);
  }
  week_table_->setHorizontalHeaderLabels(headers);
  QStringList row_labels;
  for (int r = 0; r < static_cast<int>(state_.habits.size()); ++r) {
    const HabitRow& habit = state_.habits[static_cast<size_t>(r)];
    row_labels << QString::fromStdString(habit.title);
    for (int c = 0; c < cols; ++c) {
      const WeekDayRow& day = state_.week.days[static_cast<size_t>(c)];
      QString cell;
      for (const HabitRow& logged : day.habits) {
        if (logged.id == habit.id) {
          cell = logged.done ? tr("done") : QString::fromStdString(logged.outcome);
          break;
        }
      }
      auto* item = new QTableWidgetItem(cell);
      item->setTextAlignment(Qt::AlignCenter);
      week_table_->setItem(r, c, item);
    }
  }
  week_table_->setVerticalHeaderLabels(row_labels);
}

void TodayWidget::rebuild_hours() {
  if (state_.hours.start.empty() || state_.hours.days.empty()) {
    hours_label_->setText(tr("No hours loaded"));
    hours_table_->clear();
    hours_table_->setRowCount(0);
    hours_table_->setColumnCount(0);
    return;
  }
  hours_label_->setText(
      QString("%1 – %2 · recorded %3 d · %4 hand · %5 delegated")
          .arg(QString::fromStdString(state_.hours.start),
               QString::fromStdString(state_.hours.end))
          .arg(state_.hours.recorded_days)
          .arg(state_.hours.hand_minutes)
          .arg(state_.hours.delegated_minutes));
  const int cols = static_cast<int>(state_.hours.days.size());
  hours_table_->setColumnCount(cols);
  hours_table_->setRowCount(2);
  QStringList headers;
  for (const HoursDayRow& day : state_.hours.days) {
    headers << QString::fromStdString(day.date);
  }
  hours_table_->setHorizontalHeaderLabels(headers);
  hours_table_->setVerticalHeaderLabels({tr("Hand"), tr("Delegated")});
  for (int c = 0; c < cols; ++c) {
    const HoursDayRow& day = state_.hours.days[static_cast<size_t>(c)];
    QString hand;
    QString delegated;
    if (day.recorded) {
      if (day.hand_minutes) hand = QString::number(*day.hand_minutes);
      if (day.delegated_minutes) delegated = QString::number(*day.delegated_minutes);
    }
    auto* hand_item = new QTableWidgetItem(hand);
    hand_item->setTextAlignment(Qt::AlignCenter);
    hours_table_->setItem(0, c, hand_item);
    auto* delegated_item = new QTableWidgetItem(delegated);
    delegated_item->setTextAlignment(Qt::AlignCenter);
    hours_table_->setItem(1, c, delegated_item);
  }
}

void TodayWidget::rebuild_lists() {
  inbox_list_->clear();
  for (const TaskRow& row : state_.inbox) {
    inbox_list_->addItem(QString::fromStdString(row.title));
  }
  task_list_->clear();
  for (const TaskRow& row : state_.tasks) {
    task_list_->addItem(QString("%1 (%2)").arg(QString::fromStdString(row.title),
                                              QString::fromStdString(row.status)));
  }
  card_list_->clear();
  for (const CardRow& row : state_.cards) {
    const QString label = row.drill ? QString("%1 · drill ^%2").arg(QString::fromStdString(row.title),
                                                                   QString::fromStdString(row.anchor_slug))
                                    : QString::fromStdString(row.title);
    card_list_->addItem(label);
  }
}

void TodayWidget::show_selected_card() {
  const bool have = selected_card_ >= 0 && selected_card_ < static_cast<int>(state_.cards.size());
  if (!have) {
    card_front_->setText(tr("No card selected"));
    card_back_->clear();
    drill_fail_btn_->setVisible(false);
    grade_again_btn_->setVisible(false);
    return;
  }
  const CardRow& card = state_.cards[static_cast<size_t>(selected_card_)];
  card_front_->setText(front_revealed_ ? QString::fromStdString(card.front) : tr("Front hidden"));
  card_back_->setText(tr("Back hidden"));
  drill_fail_btn_->setVisible(card.drill);
  grade_again_btn_->setVisible(!card.drill);
}

void TodayWidget::reveal_card_front() {
  front_revealed_ = true;
  show_selected_card();
  if (selected_card_ >= 0 && selected_card_ < static_cast<int>(state_.cards.size())) {
    card_front_->setText(QString::fromStdString(state_.cards[static_cast<size_t>(selected_card_)].front));
  }
}

void TodayWidget::capture_inbox_local(const std::string& title) {
  std::string error;
  if (inbox_capture_body(title, &error).empty()) {
    show_status(QString::fromStdString(error), "error");
    return;
  }
  TaskRow row;
  row.id = "local";
  row.title = title;
  row.status = "todo";
  row.kind = "task";
  state_.inbox.push_back(row);
  inbox_edit_->clear();
  rebuild_lists();
}

void TodayWidget::set_habit_local(const std::string& id, bool done) {
  for (HabitRow& habit : state_.habits) {
    if (habit.id == id) habit.done = done;
  }
}

void TodayWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) {
    show_status(tr("Offline mode — no control server attached."), "muted");
    return;
  }
  status_strip_->set_loading(tr("Loading today…"));
  ApiRequest req;
  req.path = QStringLiteral("/today");
  req.parse_json = false;
  api_->send(req, this, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      status_strip_->set_error(tr("Could not load today: %1").arg(resp.error));
      show_status(resp.error, "error");
      return;
    }
    status_strip_->clear();
    std::string error;
    apply_today(parse_today(resp.raw_body.toStdString(), &error));
    if (!error.empty()) show_status(QString::fromStdString(error), "error");
  });
#else
  show_status(tr("API client disabled in this build."), "muted");
#endif
}

void TodayWidget::post(const std::string& path, const std::string& body) {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  ApiRequest req;
  req.verb = "POST";
  req.path = QString::fromStdString(path);
  req.body = QByteArray::fromStdString(body);
  req.content_type = "application/json";
  req.parse_json = false;
  api_->send(req, this, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      show_status(resp.error, "error");
      return;
    }
    reload();
  });
#else
  (void)path;
  (void)body;
#endif
}

void TodayWidget::show_status(const QString& text, const char* tone) {
  status_label_->setText(text);
  ui::set_label_tone(status_label_, tone);
}

TodayScreen::TodayScreen(QWidget* parent) : widget_(new TodayWidget(parent)) {}

void TodayScreen::attach(const ScreenContext& ctx) { widget_->set_api(ctx.api); }

void TodayScreen::on_activated(const NavigationRequest& request) {
  (void)request;
  widget_->reload();
}

std::vector<ScreenCommand> TodayScreen::commands() {
  return {{"today.refresh", "Refresh Today", "Today", "F5", "reload today",
           [this] { widget_->reload(); }}};
}

}  // namespace rp::dashboard::today
