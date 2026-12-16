#include "screens/ca_orchestrate/ca_orchestrate_dialogs.hpp"

#include <QFontDatabase>
#include <QFrame>
#include <QHBoxLayout>
#include <QKeyEvent>
#include <QScrollArea>

#include "screens/ca_overview/ca_tone.hpp"
#include "screens/ca_overview/ca_widgets.hpp"
#include "screens/ca_tasks/ca_widgets.hpp"
#include "screens/ca_orchestrate/ca_orchestrate_dialogs_detail.hpp"

namespace rp::dashboard::ca_orchestrate {

namespace ov = ca_overview_ops;
using ov::qs;

using detail_ca_orchestrate_dialogs::button;

namespace {

QString pill_tone(Tone tone) {
  switch (tone) {
    case Tone::kOk:
      return QStringLiteral("ok");
    case Tone::kWarn:
      return QStringLiteral("warn");
    case Tone::kError:
      return QStringLiteral("error");
    default:
      return QStringLiteral("muted");
  }
}

QLabel* mono_label(QWidget* parent, const QString& text) {
  auto* label = new QLabel(text, parent);
  label->setFont(QFontDatabase::systemFont(QFontDatabase::FixedFont));
  label->setTextInteractionFlags(Qt::TextSelectableByMouse);
  label->setWordWrap(true);
  return label;
}

std::string first_line(const std::string& text, size_t max = 90) {
  std::string line = text.substr(0, text.find('\n'));
  if (line.size() > max) line = line.substr(0, max) + "...";
  return line;
}

}  // namespace

// ---- TaskDialog ------------------------------------------------------------------------

TaskDialog::TaskDialog(QWidget* parent) : QDialog(parent) {
  setObjectName(QStringLiteral("caOrchestrateTaskDialog"));
  setWindowTitle(QStringLiteral("Task"));
  setModal(false);
  resize(860, 620);
  auto* layout = new QVBoxLayout(this);

  auto* head = new QHBoxLayout();
  title_ = ov::card_title(this, QStringLiteral("No task yet"));
  title_->setWordWrap(true);
  head->addWidget(title_, 1);
  pill_ = ca_work::make_pill(this);
  head->addWidget(pill_);
  layout->addLayout(head);
  meta_ = ov::muted_label(this, QString());
  layout->addWidget(meta_);

  layout->addWidget(ov::card_title(this, QStringLiteral("Transcript")));
  log_ = ov::make_table(this, {QStringLiteral("Seq"), QStringLiteral("Source"), QStringLiteral("Type"),
                               QStringLiteral("Content")},
                        "caOrchestrateTaskLog");
  layout->addWidget(log_, 3);

  layout->addWidget(ov::card_title(this, QStringLiteral("Result")));
  result_ = new QPlainTextEdit(this);
  result_->setObjectName(QStringLiteral("caOrchestrateTaskResult"));
  result_->setReadOnly(true);
  result_->setMaximumHeight(110);
  layout->addWidget(result_, 1);

  question_ = ov::muted_label(this, QString());
  question_->setObjectName(QStringLiteral("caOrchestrateTaskQuestion"));
  layout->addWidget(question_);
  input_ = new QPlainTextEdit(this);
  input_->setObjectName(QStringLiteral("caOrchestrateTaskInput"));
  input_->setPlaceholderText(QStringLiteral("Answer the agent (ASK_USER) ..."));
  input_->setMaximumHeight(80);
  layout->addWidget(input_);

  auto* buttons = new QHBoxLayout();
  buttons->addStretch(1);
  cancel_ = button(this, QStringLiteral("Cancel task"), "caOrchestrateTaskCancel");
  send_ = button(this, QStringLiteral("Send input"), "caOrchestrateTaskSend");
  auto* close = button(this, QStringLiteral("Close"), "caOrchestrateTaskClose");
  buttons->addWidget(cancel_);
  buttons->addWidget(send_);
  buttons->addWidget(close);
  layout->addLayout(buttons);

  connect(close, &QPushButton::clicked, this, &QDialog::hide);
  connect(send_, &QPushButton::clicked, this, [this] {
    const std::string text = input_->toPlainText().toStdString();
    if (text.empty() || task_id_.empty() || !on_send_input) return;
    on_send_input(task_id_, text);
  });
  connect(cancel_, &QPushButton::clicked, this, [this] {
    if (on_cancel) on_cancel();
  });
  set_busy(false);
}

void TaskDialog::show_run(const RunSession& run) {
  task_id_ = run.task_id();
  live_ = run.live();
  setWindowTitle(task_id_.empty() ? QStringLiteral("Task") : QStringLiteral("Task %1").arg(qs(task_id_)));
  title_->setText(task_id_.empty() ? QStringLiteral("No task has been run from this screen yet")
                                   : qs(first_line(run.task())));
  ca_work::set_pill(pill_, qs(phase_label(run.phase())), pill_tone(phase_tone(run.phase())));
  meta_->setText(task_id_.empty() ? QStringLiteral("Run a task from Setup & Config to follow it here.")
                                  : QStringLiteral("ID %1  |  %2 events").arg(qs(task_id_)).arg(run.log().size()));

  log_->setRowCount(static_cast<int>(run.log().size()));
  int row = 0;
  for (const LogLine& line : run.log()) {
    log_->setItem(row, 0, ov::num_cell(line.seq > 0 ? std::to_string(line.seq) : "-"));
    log_->setItem(row, 1, ov::cell(line.source));
    log_->setItem(row, 2, ov::cell(line.event_type));
    log_->setItem(row, 3, ov::cell(first_line(line.content, 400)));
    ++row;
  }
  ov::fit_columns(log_, 200);
  log_->scrollToBottom();

  if (!run.result().empty()) {
    result_->setPlainText(qs(run.result()));
  } else if (!run.error().empty()) {
    result_->setPlainText(qs(run.error()));
  } else {
    result_->setPlainText(run.live() ? QStringLiteral("The run is still going.") : QString());
  }

  const Prompt& prompt = run.prompt();
  if (prompt.kind == Prompt::Kind::kQuestion) {
    question_->setText(QStringLiteral("%1 asks: %2").arg(qs(prompt.source), qs(prompt.question)));
  } else if (prompt.kind == Prompt::Kind::kAuthorization) {
    question_->setText(QStringLiteral("Waiting for authorization to ask %1. Answer it in Approvals.")
                           .arg(qs(prompt.role)));
  } else {
    question_->setText(live_ ? QStringLiteral("No question is waiting. Input sent now goes to the task's next question.")
                             : QString());
  }
  set_busy(busy_);
}

void TaskDialog::set_busy(bool busy) {
  busy_ = busy;  // kept: show_run on a later event must not re-enable a button whose request is out
  send_->setEnabled(!busy && live_);
  input_->setEnabled(live_);
  cancel_->setEnabled(!busy && live_);
}

// ---- OsToolDialog ----------------------------------------------------------------------

OsToolDialog::OsToolDialog(QWidget* parent) : QDialog(parent) {
  setObjectName(QStringLiteral("caOrchestrateOsToolDialog"));
  setWindowTitle(QStringLiteral("Tool approval required"));
  setModal(false);
  resize(720, 560);
  auto* layout = new QVBoxLayout(this);
  layout->addWidget(ov::card_title(this, QStringLiteral("Tool approval required")));
  layout->addWidget(ov::muted_label(
      this, QStringLiteral("These commands have not run. Approving runs the program and arguments exactly as "
                           "listed. Rejecting does not run them.")));
  error_ = new QLabel(this);
  error_->setObjectName(QStringLiteral("caOsToolError"));
  error_->setWordWrap(true);
  error_->hide();
  layout->addWidget(error_);

  auto* scroll = new QScrollArea(this);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  list_ = new QWidget(scroll);
  list_->setObjectName(QStringLiteral("caOsToolList"));
  list_layout_ = new QVBoxLayout(list_);
  list_layout_->setContentsMargins(0, 0, 0, 0);
  list_layout_->addStretch(1);
  scroll->setWidget(list_);
  layout->addWidget(scroll, 1);

  auto* bottom = new QHBoxLayout();
  bottom->addStretch(1);
  auto* close = button(this, QStringLiteral("Close"), "caOsToolClose");
  bottom->addWidget(close);
  layout->addLayout(bottom);
  connect(close, &QPushButton::clicked, this, &QDialog::hide);
}

void OsToolDialog::show_proposals(const std::vector<OsToolProposal>& proposals, const std::string& busy_id) {
  while (list_layout_->count() > 1) {
    QLayoutItem* item = list_layout_->takeAt(0);
    if (QWidget* old = item->widget()) {
      old->hide();
      old->setParent(nullptr);  // out of list() at once; a clicked button may still be on the stack
      old->deleteLater();
    }
    delete item;
  }
  if (proposals.empty()) {
    list_layout_->insertWidget(0, ov::muted_label(list_, QStringLiteral("No tool call is waiting for approval.")));
    return;
  }
  int index = 0;
  for (const OsToolProposal& p : proposals) {
    QVBoxLayout* col = nullptr;
    auto* card = ov::make_card(list_, QString(), &col);
    card->setObjectName(QStringLiteral("statCard"));
    card->setProperty("proposal_id", qs(p.id));
    card->setAccessibleName(QStringLiteral("caOsToolProposal-%1").arg(qs(p.id)));
    if (!p.unreadable.empty()) {
      auto* why = new QLabel(qs(p.unreadable), card);
      why->setWordWrap(true);
      ov::set_label_tone(why, Tone::kWarn);
      col->addWidget(why);
    } else {
      col->addWidget(ov::muted_label(card, QStringLiteral("Program")));
      auto* program = mono_label(card, qs(p.program));
      program->setObjectName(QStringLiteral("caOsToolProgram"));
      col->addWidget(program);
      col->addWidget(ov::muted_label(card, QStringLiteral("Arguments")));
      if (p.args.empty()) col->addWidget(ov::muted_label(card, QStringLiteral("No arguments")));
      for (size_t i = 0; i < p.args.size(); ++i) {
        auto* arg = mono_label(card, QStringLiteral("%1.  %2").arg(i + 1).arg(qs(p.args[i])));
        arg->setObjectName(QStringLiteral("caOsToolArg"));
        col->addWidget(arg);
      }
      auto* cwd = mono_label(card, QStringLiteral("Working directory  %1").arg(qs(p.cwd)));
      col->addWidget(cwd);
    }
    const bool busy = busy_id == p.id;
    auto* row = new QHBoxLayout();
    row->addStretch(1);
    auto* reject = button(card, busy ? QStringLiteral("Working...") : QStringLiteral("Reject"), "caOsToolReject");
    auto* approve = button(card, busy ? QStringLiteral("Working...") : QStringLiteral("Approve and run"),
                           "caOsToolApprove");
    reject->setEnabled(!busy && busy_id.empty());
    approve->setEnabled(!busy && busy_id.empty() && p.unreadable.empty());
    row->addWidget(reject);
    row->addWidget(approve);
    col->addLayout(row);
    const std::string id = p.id;
    connect(reject, &QPushButton::clicked, this, [this, id] {
      if (on_decide) on_decide(id, false);
    });
    connect(approve, &QPushButton::clicked, this, [this, id] {
      if (on_decide) on_decide(id, true);
    });
    list_layout_->insertWidget(index++, card);
  }
}

void OsToolDialog::set_error(const QString& text) {
  error_->setText(text);
  ov::set_label_tone(error_, Tone::kError);
  error_->setVisible(!text.isEmpty());
}

}  // namespace rp::dashboard::ca_orchestrate
