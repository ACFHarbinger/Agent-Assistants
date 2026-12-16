#include "bus_screen.hpp"

#include <QAbstractItemView>
#include <QBrush>
#include <QColor>
#include <QDateTime>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSplitter>

#include "bus_row_style.hpp"
#include "core/json/json_lite.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::bus {

namespace {

QString qs(const std::string& s) { return QString::fromStdString(s); }

QTableWidgetItem* cell(const QString& text, bool highlight = false) {
  auto* item = new QTableWidgetItem(text);
  item->setFlags(item->flags() & ~Qt::ItemIsEditable);
  if (highlight) {
    // Blocked status cells only; stale rows use the red edge and badge (bus_row_style).
    item->setBackground(QBrush(QColor(255, 214, 214)));
    item->setForeground(QBrush(QColor(80, 0, 0)));
  }
  return item;
}

QTableWidgetItem* status_cell(const std::string& status) {
  auto* item = cell(qs(status), status == "blocked");
  if (status == "in_progress") {
    item->setBackground(QBrush(QColor(219, 234, 254)));
    item->setForeground(QBrush(QColor(30, 58, 138)));
  } else if (status == "review") {
    item->setBackground(QBrush(QColor(254, 243, 199)));
    item->setForeground(QBrush(QColor(120, 53, 15)));
  } else if (status == "done") {
    item->setBackground(QBrush(QColor(220, 252, 231)));
    item->setForeground(QBrush(QColor(20, 83, 45)));
  }
  return item;
}

}  // namespace

void BusWidget::set_report(const Report& report) {
  report_ = report;
  claims_loaded_ = true;
  render_claims();
  render_summary();
}

void BusWidget::set_board_report(const BoardReport& report) {
  board_report_ = report;
  board_loaded_ = true;
  render_summary();
}

void BusWidget::set_questions_report(const QuestionsReport& report) {
  questions_report_ = report;
  questions_loaded_ = true;
  render_questions();
  render_summary();
  emit_questions_waiting_if_changed();
}

int64_t BusWidget::oldest_waiting_age_minutes() const {
  return rp::dashboard::bus::oldest_waiting_age_minutes(
      questions_report_, static_cast<int64_t>(QDateTime::currentSecsSinceEpoch()));
}

void BusWidget::set_feed_report(const FeedReport& report) {
  feed_report_ = report;
  feed_loaded_ = true;
  render_feed();
  render_summary();
}

void BusWidget::render_summary() {
  if (!claims_loaded_ && !board_loaded_ && !questions_loaded_ && !feed_loaded_) return;
  std::string line;
  if (claims_loaded_) {
    line = summary_line(report_);
  }
  if (board_loaded_) {
    if (!line.empty()) line += " · ";
    line += board_summary_line(board_report_);
  }
  if (questions_loaded_) {
    if (!line.empty()) line += " · ";
    line += questions_summary_line(questions_report_);
  }
  const std::string bus_name = !report_.bus_path_name.empty()
                                   ? report_.bus_path_name
                                   : (!board_report_.bus_path_name.empty()
                                          ? board_report_.bus_path_name
                                          : feed_report_.bus_path_name);
  const int64_t posts = claims_loaded_ ? report_.posts
                                       : (board_loaded_ ? board_report_.posts : feed_report_.posts);
  if (!bus_name.empty()) {
    line += " · " + bus_name + ", " + std::to_string(posts) + " posts";
  }
  if (claims_loaded_) {
    line += " · stale after " + format_age(report_.stale_after_minutes);
  }
  summary_->setText(qs(line));
}

void BusWidget::render_questions() {
  questions_summary_->setText(qs(questions_summary_line(questions_report_)));
  const int64_t waiting = questions_report_.questions.empty()
                              ? questions_report_.waiting_count
                              : waiting_on_cross_count(questions_report_);
  if (waiting > 0) {
    tabs_->setTabText(1, QString("Waiting on Cross (%1)").arg(waiting));
  } else {
    tabs_->setTabText(1, "Waiting on Cross");
  }

  const std::string desired_id =
      !pending_focus_question_id_.empty() ? pending_focus_question_id_ : selected_question_id_;

  questions_table_->setRowCount(static_cast<int>(questions_report_.questions.size()));
  for (int i = 0; i < static_cast<int>(questions_report_.questions.size()); ++i) {
    const auto& q = questions_report_.questions[static_cast<size_t>(i)];
    questions_table_->setItem(i, 0, cell(qs(q.id)));
    questions_table_->setItem(i, 1, cell(qs(q.from)));
    questions_table_->setItem(i, 2, cell(qs(q.task)));
    questions_table_->setItem(i, 3, cell(qs(q.title)));
    questions_table_->setItem(i, 4, status_cell(q.answered ? "done" : "blocked"));
    style_row(questions_table_, i, q.from, false, 4);
  }
  if (!questions_report_.questions.empty()) {
    if (!desired_id.empty() && select_question_by_id(desired_id)) {
      if (desired_id == pending_focus_question_id_) pending_focus_question_id_.clear();
    } else {
      questions_table_->selectRow(0);
      render_selected_question(0);
    }
  } else {
    selected_question_id_.clear();
    clear_option_buttons();
    question_title_->setText("No questions waiting on Cross.");
    question_body_->clear();
    send_reply_btn_->setEnabled(false);
  }
}

bool BusWidget::select_question_by_id(const std::string& question_id) {
  if (question_id.empty() || !questions_table_) return false;
  for (int i = 0; i < static_cast<int>(questions_report_.questions.size()); ++i) {
    if (questions_report_.questions[static_cast<size_t>(i)].id == question_id) {
      questions_table_->setCurrentCell(i, 0);
      questions_table_->selectRow(i);
      if (auto* item = questions_table_->item(i, 0)) {
        questions_table_->scrollToItem(item);
      }
      render_selected_question(i);
      return true;
    }
  }
  return false;
}

void BusWidget::emit_questions_waiting_if_changed() {
  const int waiting = questions_report_.questions.empty()
                          ? static_cast<int>(questions_report_.waiting_count)
                          : waiting_on_cross_count(questions_report_);
  const Question* newest = newest_waiting_question(questions_report_);
  const QString newest_id = newest ? qs(newest->id) : QString();
  const QString newest_title = newest ? qs(newest->title) : QString();
  const QString newest_from = newest ? qs(newest->from) : QString();

  if (waiting == last_waiting_count_ && newest_id == last_newest_question_id_ &&
      newest_title == last_newest_question_title_ && newest_from == last_newest_question_from_) {
    return;
  }
  last_waiting_count_ = waiting;
  last_newest_question_id_ = newest_id;
  last_newest_question_title_ = newest_title;
  last_newest_question_from_ = newest_from;
  emit questions_waiting_changed(waiting, newest_id, newest_title, newest_from);
}

void BusWidget::clear_option_buttons() {
  for (auto* btn : option_buttons_) {
    options_row_->removeWidget(btn);
    btn->deleteLater();
  }
  option_buttons_.clear();
}

void BusWidget::render_selected_question(int row) {
  clear_option_buttons();
  if (row < 0 || row >= static_cast<int>(questions_report_.questions.size())) {
    selected_question_id_.clear();
    send_reply_btn_->setEnabled(false);
    return;
  }
  const auto& q = questions_report_.questions[static_cast<size_t>(row)];
  selected_question_id_ = q.id;
  question_title_->setText(qs(q.title + " (" + q.from + ", " + q.id + ")"));

  std::string body_text = q.body;
  if (!q.answers.empty()) {
    body_text += "\n\n--- Answers ---";
    for (const auto& a : q.answers) {
      body_text += "\n[" + a.ts + "] " + a.from + ": " + a.body;
    }
  }
  question_body_->setPlainText(qs(body_text));

  for (const auto& opt : q.options) {
    const QString label = opt.label.empty() ? qs(opt.key)
                                            : qs("(" + opt.key + ") " + opt.label);
    auto* btn = new QPushButton(label, this);
    const std::string key = opt.key;
    connect(btn, &QPushButton::clicked, this, [this, key] { submit_answer(key); });
    options_row_->addWidget(btn);
    option_buttons_.push_back(btn);
  }
  send_reply_btn_->setEnabled(true);
}

void BusWidget::submit_answer(const std::string& option_key) {
  if (selected_question_id_.empty()) return;
  const std::string note = reply_edit_->text().trimmed().toStdString();
  if (option_key.empty() && note.empty()) {
    answer_status_->setText("Enter a reply or click an option button.");
    return;
  }
  if (answer_handler_) {
    answer_handler_(selected_question_id_, option_key, note);
    reply_edit_->clear();
    answer_status_->setText(qs("Answered " + selected_question_id_ +
                               (option_key.empty() ? "" : " (" + option_key + ")")));
    return;
  }
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  QJsonObject payload;
  payload.insert("reply_to", qs(selected_question_id_));
  if (!option_key.empty()) payload.insert("option", qs(option_key));
  if (!note.empty()) payload.insert("body", qs(note));
  answer_status_->setText("Sending answer…");
  api_->post_json("/bus/answer", payload, [this](const ApiResponse& resp) {
    if (!resp.ok) {
      answer_status_->setText("Answer failed: " + resp.error);
      return;
    }
    reply_edit_->clear();
    answer_status_->setText("Answer recorded on bus.");
    reload();
  });
#endif
}

void BusWidget::render_claims() {
  if (!claims_loaded_) return;
  gpu_table_->setRowCount(static_cast<int>(report_.gpu_slots.size()));
  for (int i = 0; i < static_cast<int>(report_.gpu_slots.size()); ++i) {
    const auto& s = report_.gpu_slots[static_cast<size_t>(i)];
    gpu_table_->setItem(i, 0, cell(QString::number(s.slot)));
    gpu_table_->setItem(i, 1, cell(s.held ? "held" : "free"));
    gpu_table_->setItem(i, 2, cell(qs(s.holder)));
    gpu_table_->setItem(
        i, 3, cell(s.held ? qs(s.since + " (" + format_age(s.age_minutes) + ")") : ""));
    gpu_table_->setItem(i, 4, cell(qs(s.title)));
    style_row(gpu_table_, i, s.held ? s.holder : std::string(), s.stale);
  }

  claims_table_->setRowCount(static_cast<int>(report_.open_claims.size()));
  for (int i = 0; i < static_cast<int>(report_.open_claims.size()); ++i) {
    const auto& c = report_.open_claims[static_cast<size_t>(i)];
    claims_table_->setItem(i, 0, cell(qs(c.ts) + (c.time_known ? "" : " (date only)")));
    claims_table_->setItem(i, 1, cell(qs(format_age(c.age_minutes))));
    claims_table_->setItem(i, 2, cell(qs(c.agent_label.empty() ? c.agent : c.agent_label)));
    claims_table_->setItem(i, 3, cell(qs(slots_text(c.gpu_slot_ids))));
    claims_table_->setItem(i, 4, cell(qs(c.title)));
    claims_table_->setItem(i, 5, cell(QString::number(c.line)));
    style_row(claims_table_, i, c.agent, c.stale);
  }
}

void BusWidget::render_feed() {
  feed_summary_->setText(qs(feed_summary_line(feed_report_)));
  feed_table_->setRowCount(static_cast<int>(feed_report_.events.size()));
  for (int i = 0; i < static_cast<int>(feed_report_.events.size()); ++i) {
    const auto& ev = feed_report_.events[static_cast<size_t>(i)];
    feed_table_->setItem(i, 0, cell(qs(ev.when)));
    feed_table_->setItem(i, 1, cell(qs(ev.kind)));
    feed_table_->setItem(i, 2, cell(qs(ev.agent)));
    feed_table_->setItem(i, 3, cell(qs(ev.task)));
    feed_table_->setItem(i, 4, cell(qs(ev.title)));
    feed_table_->setItem(i, 5, cell(QString::number(ev.line)));
    style_row(feed_table_, i, ev.agent, false);
  }
  if (!feed_report_.events.empty()) {
    const int last = static_cast<int>(feed_report_.events.size()) - 1;
    feed_table_->selectRow(last);
    render_selected_feed_event(last);
  } else {
    feed_body_->clear();
  }
}

void BusWidget::render_selected_feed_event(int row) {
  if (row < 0 || row >= static_cast<int>(feed_report_.events.size())) {
    feed_body_->clear();
    return;
  }
  const auto& ev = feed_report_.events[static_cast<size_t>(row)];
  feed_body_->setPlainText(qs(ev.body.empty() ? ev.title : ev.body));
}

BusScreen::BusScreen(QWidget* parent) : QObject(nullptr) {
  widget_ = new BusWidget(parent);
  QObject::connect(widget_, &BusWidget::questions_waiting_changed, this,
                   &BusScreen::questions_waiting_changed);
}

rp::dashboard::ScreenDescriptor BusScreen::descriptor() const {
  return {"bus", "Agent Bus & Questions", "Command & Telemetry",
          "Questions waiting on Cross (answer in place), task board, claims & GPU slots, and raw feed"};
}

void BusScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void BusScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  widget_->reload();
  if (auto it = request.params.find("question_id"); it != request.params.end() && !it->second.empty()) {
    widget_->focus_questions_tab(qs(it->second));
  } else if (auto it2 = request.params.find("question");
             it2 != request.params.end() && !it2->second.empty()) {
    widget_->focus_questions_tab(qs(it2->second));
  } else if (auto tab = request.params.find("tab");
             tab != request.params.end() && tab->second == "questions") {
    widget_->focus_questions_tab();
  }
}

void BusScreen::focus_questions_tab(const QString& question_id) {
  if (widget_) widget_->focus_questions_tab(question_id);
}

void BusScreen::refresh_from_push() {
  if (widget_) widget_->refresh_from_push();
}

}  // namespace rp::dashboard::bus
