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
#include "ui/theme/theme_metrics.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::bus {

BusWidget::BusWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void BusWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });

  auto* top = new QHBoxLayout();
  refresh_btn_ = new QPushButton("Refresh", this);
  connect(refresh_btn_, &QPushButton::clicked, this, [this] { reload(); });
  top->addWidget(refresh_btn_);
  top->addStretch();
  layout->addLayout(top);

  error_label_ = new QLabel(this);
  error_label_->setWordWrap(true);
  layout->addWidget(error_label_);

  summary_ = new QLabel("Not loaded yet.", this);
  summary_->setWordWrap(true);
  layout->addWidget(summary_);

  tabs_ = new QTabWidget(this);
  tabs_->addTab(build_board_tab(), "Board");
  tabs_->addTab(build_questions_tab(), "Waiting on Cross");
  tabs_->addTab(build_claims_tab(), "Claims & GPU");
  tabs_->addTab(build_feed_tab(), "Raw Feed");
  layout->addWidget(tabs_, 1);
}

QWidget* BusWidget::build_board_tab() {
  auto* tab = new QWidget(this);
  auto* layout = new QVBoxLayout(tab);
  kanban_ = new KanbanBoard(tab);
  layout->addWidget(kanban_, 1);
  return tab;
}

QWidget* BusWidget::build_questions_tab() {
  auto* tab = new QWidget(this);
  auto* layout = new QVBoxLayout(tab);

  auto* bar = new QHBoxLayout();
  show_answered_ = new QCheckBox("Show answered", tab);
  connect(show_answered_, &QCheckBox::toggled, this, [this] { reload_questions_only(); });
  bar->addWidget(show_answered_);
  ui::theme_add_space(tab, bar, "space_xl");
  questions_summary_ = new QLabel("0 waiting on Cross", tab);
  bar->addWidget(questions_summary_, 1);
  layout->addLayout(bar);

  auto* splitter = new QSplitter(Qt::Vertical, tab);

  questions_table_ = new QTableWidget(0, 5, splitter);
  questions_table_->setHorizontalHeaderLabels({"ID", "From", "Task", "Title", "State"});
  questions_table_->horizontalHeader()->setStretchLastSection(true);
  questions_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  questions_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  questions_table_->setSelectionMode(QAbstractItemView::SingleSelection);
  install_row_style(questions_table_);
  connect(questions_table_, &QTableWidget::currentCellChanged, this,
          [this](int currentRow, int, int, int) { render_selected_question(currentRow); });
  splitter->addWidget(questions_table_);

  auto* detail = new QWidget(splitter);
  auto* dlay = new QVBoxLayout(detail);
  question_title_ = new QLabel("Select a question to view and answer in place.", detail);
  question_title_->setWordWrap(true);
  dlay->addWidget(question_title_);

  question_body_ = new QPlainTextEdit(detail);
  question_body_->setReadOnly(true);
  question_body_->setMinimumHeight(80);
  dlay->addWidget(question_body_, 1);

  options_row_ = new QHBoxLayout();
  dlay->addLayout(options_row_);

  auto* reply_row = new QHBoxLayout();
  reply_edit_ = new QLineEdit(detail);
  reply_edit_->setPlaceholderText("Optional note or free-text answer…");
  send_reply_btn_ = new QPushButton("Send reply", detail);
  send_reply_btn_->setEnabled(false);
  connect(send_reply_btn_, &QPushButton::clicked, this, [this] { submit_answer(""); });
  reply_row->addWidget(reply_edit_, 1);
  reply_row->addWidget(send_reply_btn_);
  dlay->addLayout(reply_row);

  answer_status_ = new QLabel(detail);
  answer_status_->setWordWrap(true);
  dlay->addWidget(answer_status_);

  splitter->addWidget(detail);
  splitter->setStretchFactor(0, 1);
  splitter->setStretchFactor(1, 1);
  layout->addWidget(splitter, 1);
  return tab;
}

QWidget* BusWidget::build_claims_tab() {
  auto* tab = new QWidget(this);
  auto* layout = new QVBoxLayout(tab);

  layout->addWidget(new QLabel("GPU slots", tab));
  gpu_table_ = new QTableWidget(0, 5, tab);
  gpu_table_->setHorizontalHeaderLabels({"Slot", "State", "Held by", "Since", "Claim"});
  gpu_table_->horizontalHeader()->setStretchLastSection(true);
  gpu_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  gpu_table_->setMaximumHeight(140);
  install_row_style(gpu_table_);
  layout->addWidget(gpu_table_);

  layout->addWidget(new QLabel("Open claims (stale ones marked STALE with a red edge)", tab));
  claims_table_ = new QTableWidget(0, 6, tab);
  claims_table_->setHorizontalHeaderLabels({"Since", "Age", "Agent", "GPU", "Claim", "Line"});
  claims_table_->horizontalHeader()->setStretchLastSection(true);
  claims_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  claims_table_->setColumnWidth(0, 210);  // room for the timestamp and the STALE badge
  install_row_style(claims_table_);
  layout->addWidget(claims_table_, 1);
  return tab;
}

QWidget* BusWidget::build_feed_tab() {
  auto* tab = new QWidget(this);
  auto* layout = new QVBoxLayout(tab);

  feed_summary_ = new QLabel("0 events", tab);
  layout->addWidget(feed_summary_);

  auto* splitter = new QSplitter(Qt::Vertical, tab);
  feed_table_ = new QTableWidget(0, 6, splitter);
  feed_table_->setHorizontalHeaderLabels({"When", "Type", "Agent", "Task", "Title", "Line"});
  feed_table_->horizontalHeader()->setStretchLastSection(true);
  feed_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  feed_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  feed_table_->setSelectionMode(QAbstractItemView::SingleSelection);
  install_row_style(feed_table_);
  connect(feed_table_, &QTableWidget::currentCellChanged, this,
          [this](int currentRow, int, int, int) { render_selected_feed_event(currentRow); });
  splitter->addWidget(feed_table_);

  feed_body_ = new QPlainTextEdit(splitter);
  feed_body_->setReadOnly(true);
  feed_body_->setPlaceholderText("Select an event to read its Markdown body.");
  feed_body_->setMinimumHeight(80);
  splitter->addWidget(feed_body_);
  splitter->setStretchFactor(0, 2);
  splitter->setStretchFactor(1, 1);

  layout->addWidget(splitter, 1);
  return tab;
}

void BusWidget::set_api(ApiClient* api) {
  api_ = api;
  kanban_->set_api(api);
}

void BusWidget::set_answer_handler(AnswerHandler handler) {
  answer_handler_ = std::move(handler);
}

void BusWidget::focus_questions_tab(const QString& question_id) {
  if (tabs_) tabs_->setCurrentIndex(1);
  const std::string target = question_id.trimmed().toStdString();
  if (!target.empty()) {
    pending_focus_question_id_ = target;
    if (select_question_by_id(target)) {
      pending_focus_question_id_.clear();
    }
  } else if (questions_table_ && questions_table_->rowCount() > 0 &&
             questions_table_->currentRow() < 0) {
    questions_table_->selectRow(0);
    render_selected_question(0);
  }
  if (questions_table_) questions_table_->setFocus();
}

void BusWidget::refresh_from_push() { reload_questions_only(); }

void BusWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Reading the agent bus…"));

  api_->get_json("/bus/claims", [this](const ApiResponse& resp) {
    if (!resp.ok) {
      if (resp.status == 403) {  // the server answered: nothing to start or retry
        status_strip_->set_empty(resp.error, QString());
        error_label_->clear();
        return;
      }
      status_strip_->set_error(resp.error.isEmpty() ? QStringLiteral("Cannot reach the control server")
                                                    : resp.error);
      error_label_->setText("bus failed: " + resp.error);
      return;
    }
    rp::dashboard::json_lite::Value root;
    if (!rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(),
                                         root)) {
      status_strip_->settle();
      error_label_->setText("bus: invalid JSON");
      return;
    }
    Report report;
    if (!parse_report(root, report)) {
      status_strip_->settle();
      error_label_->setText("bus: unexpected shape");
      return;
    }
    status_strip_->settle();
    error_label_->clear();
    set_report(report);
  });

  kanban_->reload();

  // /bus/board only feeds the summary line; the Board tab reads /board/project.
  api_->get_json("/bus/board", [this](const ApiResponse& resp) {
    if (!resp.ok) return;
    rp::dashboard::json_lite::Value root;
    BoardReport board;
    if (rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(),
                                        root) &&
        parse_board_report(root, board)) {
      set_board_report(board);
    }
  });

  reload_questions_only();

  api_->get_json("/bus/feed?limit=100", [this](const ApiResponse& resp) {
    if (!resp.ok) {
      feed_summary_->setText("Feed unavailable (" + resp.error + ")");
      return;
    }
    rp::dashboard::json_lite::Value root;
    FeedReport feed;
    if (rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(),
                                        root) &&
        parse_feed_report(root, feed)) {
      set_feed_report(feed);
    }
  });
#endif
}

void BusWidget::reload_questions_only() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  if (questions_in_flight_) {
    questions_refresh_pending_ = true;
    return;
  }
  questions_in_flight_ = true;
  questions_refresh_pending_ = false;
  const QString path =
      show_answered_->isChecked() ? QStringLiteral("/bus/questions?all=1")
                                  : QStringLiteral("/bus/questions");
  api_->get_json(path, [this](const ApiResponse& resp) {
    questions_in_flight_ = false;
    if (!resp.ok) {
      questions_summary_->setText("Questions unavailable (" + resp.error + ")");
    } else {
      rp::dashboard::json_lite::Value root;
      QuestionsReport qr;
      if (rp::dashboard::json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(),
                                          root) &&
          parse_questions_report(root, qr)) {
        set_questions_report(qr);
      }
    }
    if (questions_refresh_pending_) {
      questions_refresh_pending_ = false;
      reload_questions_only();
    }
  });
#endif
}

}  // namespace rp::dashboard::bus
