// Orchestrate: the approvals dialog.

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

// ---- ApprovalDialog --------------------------------------------------------------------

ApprovalDialog::ApprovalDialog(QWidget* parent) : QDialog(parent) {
  setObjectName(QStringLiteral("caOrchestrateApprovalDialog"));
  setWindowTitle(QStringLiteral("Approvals"));
  setModal(false);
  resize(900, 820);
  auto* outer = new QVBoxLayout(this);
  // The cards scroll on a short screen instead of squeezing into each other.
  auto* scroll = new QScrollArea(this);
  scroll->setObjectName(QStringLiteral("caApprovalScroll"));
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  auto* body = new QWidget(scroll);
  auto* layout = new QVBoxLayout(body);
  layout->setContentsMargins(0, 0, 0, 0);
  scroll->setWidget(body);
  outer->addWidget(scroll, 1);

  QVBoxLayout* prompt_layout = nullptr;
  auto* prompt_card = ov::make_card(body, QString(), &prompt_layout);
  heading_ = ov::card_title(prompt_card, QStringLiteral("No agent is waiting"));
  heading_->setObjectName(QStringLiteral("caApprovalHeading"));
  prompt_layout->addWidget(heading_);
  lead_ = ov::muted_label(prompt_card, QString());
  prompt_layout->addWidget(lead_);
  question_ = new QLabel(prompt_card);
  question_->setObjectName(QStringLiteral("caApprovalQuestion"));
  question_->setWordWrap(true);
  question_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  prompt_layout->addWidget(question_);
  auto* target_row = new QHBoxLayout();
  target_row->addWidget(ov::muted_label(prompt_card, QStringLiteral("Task")));
  target_ = new QComboBox(prompt_card);
  target_->setObjectName(QStringLiteral("caApprovalTarget"));
  target_->setMinimumWidth(260);
  target_row->addWidget(target_);
  target_row->addStretch(1);
  prompt_layout->addLayout(target_row);
  answer_ = new QPlainTextEdit(prompt_card);
  answer_->setObjectName(QStringLiteral("caApprovalAnswer"));
  answer_->setPlaceholderText(QStringLiteral("Type your answer here..."));
  answer_->setMaximumHeight(100);
  prompt_layout->addWidget(answer_);
  auto* prompt_buttons = new QHBoxLayout();
  prompt_buttons->addStretch(1);
  deny_ = button(prompt_card, QStringLiteral("Deny request"), "caApprovalDeny");
  approve_ = button(prompt_card, QStringLiteral("Approve request"), "caApprovalApprove");
  submit_ = button(prompt_card, QStringLiteral("Submit answer"), "caApprovalSubmit");
  prompt_buttons->addWidget(deny_);
  prompt_buttons->addWidget(approve_);
  prompt_buttons->addWidget(submit_);
  prompt_layout->addLayout(prompt_buttons);
  layout->addWidget(prompt_card);

  QVBoxLayout* gate_layout = nullptr;
  auto* gate_card = ov::make_card(body, QStringLiteral("Workflow gates"), &gate_layout);
  gate_layout->addWidget(ov::muted_label(
      gate_card, QStringLiteral("Pending human-gated wakes. Approving a gate delivers its wake; rejecting "
                                "cancels it.")));
  gates_ = ov::make_table(gate_card,
                          {QStringLiteral("Task"), QStringLiteral("Status"), QStringLiteral("Wake"),
                           QStringLiteral("Agent"), QStringLiteral("Reason")},
                          "caApprovalGates");
  gates_->setMinimumHeight(130);
  gate_layout->addWidget(gates_, 2);
  auto* gate_buttons = new QHBoxLayout();
  auto* refresh = button(gate_card, QStringLiteral("Refresh"), "caApprovalRefresh");
  gate_buttons->addWidget(refresh);
  gate_buttons->addStretch(1);
  gate_reject_ = button(gate_card, QStringLiteral("Reject gate"), "caApprovalGateReject");
  gate_approve_ = button(gate_card, QStringLiteral("Approve gate"), "caApprovalGateApprove");
  gate_buttons->addWidget(gate_reject_);
  gate_buttons->addWidget(gate_approve_);
  gate_layout->addLayout(gate_buttons);
  layout->addWidget(gate_card, 2);

  QVBoxLayout* send_layout = nullptr;
  auto* send_card = ov::make_card(body, QStringLiteral("Gated sends"), &send_layout);
  send_layout->addWidget(ov::muted_label(
      send_card, QStringLiteral("Messages a role's gate held back. Approving delivers the send; rejecting tells "
                                "the sender why and sends nothing.")));
  sends_ = ov::make_table(send_card,
                          {QStringLiteral("From"), QStringLiteral("To"), QStringLiteral("Kind"),
                           QStringLiteral("Subject"), QStringLiteral("Reason"), QStringLiteral("Queued")},
                          "caApprovalGatedSends");
  sends_->setMinimumHeight(110);
  send_layout->addWidget(sends_, 2);
  auto* send_buttons = new QHBoxLayout();
  send_buttons->addStretch(1);
  send_reject_ = button(send_card, QStringLiteral("Reject send"), "caApprovalSendReject");
  send_approve_ = button(send_card, QStringLiteral("Approve send"), "caApprovalSendApprove");
  send_buttons->addWidget(send_reject_);
  send_buttons->addWidget(send_approve_);
  send_layout->addLayout(send_buttons);
  layout->addWidget(send_card, 2);

  QVBoxLayout* ov_layout = nullptr;
  auto* ov_card = ov::make_card(body, QStringLiteral("Oversight roles"), &ov_layout);
  ov_layout->addWidget(ov::muted_label(
      ov_card, QStringLiteral("Standing role and the role in effect now (a granted exception wins). "
                              "Advisory only; change them in Settings.")));
  oversight_ = ov::make_table(ov_card,
                              {QStringLiteral("Agent"), QStringLiteral("Standing"), QStringLiteral("In effect")},
                              "caApprovalOversight");
  oversight_->setMinimumHeight(100);
  ov_layout->addWidget(oversight_, 1);
  layout->addWidget(ov_card, 1);

  note_ = new QLabel(this);
  note_->setObjectName(QStringLiteral("caApprovalNote"));
  note_->setWordWrap(true);
  note_->hide();
  outer->addWidget(note_);
  auto* bottom = new QHBoxLayout();
  bottom->addStretch(1);
  auto* close = button(this, QStringLiteral("Close"), "caApprovalClose");
  bottom->addWidget(close);
  outer->addLayout(bottom);

  connect(close, &QPushButton::clicked, this, &QDialog::hide);
  connect(refresh, &QPushButton::clicked, this, [this] {
    if (on_refresh) on_refresh();
  });
  connect(submit_, &QPushButton::clicked, this, [this] {
    const std::string target = selected_target();
    const std::string text = answer_->toPlainText().toStdString();
    if (busy_ || target.empty() || text.empty() || !on_answer) return;
    on_answer(target, text);
  });
  connect(approve_, &QPushButton::clicked, this, [this] { answer_authorization(true); });
  connect(deny_, &QPushButton::clicked, this, [this] { answer_authorization(false); });
  connect(gate_approve_, &QPushButton::clicked, this, [this] {
    if (!resolving_ && !selected_wake().empty() && on_resolve) on_resolve(selected_wake(), true);
  });
  connect(gate_reject_, &QPushButton::clicked, this, [this] {
    if (!resolving_ && !selected_wake().empty() && on_resolve) on_resolve(selected_wake(), false);
  });
  connect(send_approve_, &QPushButton::clicked, this, [this] {
    if (!resolving_ && !selected_send().empty() && on_resolve_send) on_resolve_send(selected_send(), true);
  });
  connect(send_reject_, &QPushButton::clicked, this, [this] {
    if (!resolving_ && !selected_send().empty() && on_resolve_send) on_resolve_send(selected_send(), false);
  });
  connect(gates_, &QTableWidget::itemSelectionChanged, this, [this] { update_gate_buttons(); });
  connect(sends_, &QTableWidget::itemSelectionChanged, this, [this] { update_gate_buttons(); });
  show_prompt(Prompt(), {}, {});
  update_gate_buttons();
}

void ApprovalDialog::show_prompt(const Prompt& prompt, const std::string& task_id,
                                 const std::vector<std::string>& others) {
  const bool changed = prompt.kind != kind_;
  kind_ = prompt.kind;
  // A run this screen just started wins over an earlier pick of another client's task: its
  // question is the one this dialog shows.
  const bool new_run = !task_id.empty() && task_id != own_task_;
  own_task_ = task_id;
  const QString keep = new_run ? qs(task_id) : target_->currentData().toString();
  target_->clear();
  if (!task_id.empty()) target_->addItem(QStringLiteral("%1 (this screen's run)").arg(qs(task_id)), qs(task_id));
  for (const std::string& id : others) {
    if (id != task_id) target_->addItem(qs(id), qs(id));
  }
  const int at = target_->findData(keep);
  if (at >= 0) target_->setCurrentIndex(at);
  const bool any_target = target_->count() > 0;

  switch (prompt.kind) {
    case Prompt::Kind::kAuthorization:
      heading_->setText(QStringLiteral("Authorization required"));
      lead_->setText(QStringLiteral("An agent wants to ask a question to the %1:").arg(qs(prompt.role)));
      question_->setText(QStringLiteral("“%1”").arg(qs(prompt.question)));
      break;
    case Prompt::Kind::kQuestion:
      heading_->setText(QStringLiteral("Agent needs input"));
      lead_->setText(QStringLiteral("%1 asks:").arg(qs(prompt.source)));
      question_->setText(qs(prompt.question));
      break;
    case Prompt::Kind::kNone:
      heading_->setText(QStringLiteral("No agent is waiting"));
      lead_->setText(any_target ? QStringLiteral("Input sent now goes to the task's next question.")
                                : QStringLiteral("Questions and ASK_AGENT requests of a running task show here."));
      question_->clear();
      break;
  }
  const bool auth = prompt.kind == Prompt::Kind::kAuthorization;
  approve_->setVisible(auth);
  deny_->setVisible(auth);
  answer_->setVisible(!auth);
  submit_->setVisible(!auth);
  answer_->setEnabled(any_target);
  update_prompt_buttons();
  if (changed) answer_->clear();
}

void ApprovalDialog::answer_authorization(bool approve) {
  if (kind_ != Prompt::Kind::kAuthorization || busy_ || selected_target().empty() || !on_answer) return;
  on_answer(selected_target(), approve ? kApproved : kDenied);
}

void ApprovalDialog::keyPressEvent(QKeyEvent* event) {
  if (event->key() == Qt::Key_Escape && event->modifiers() == Qt::NoModifier &&
      kind_ == Prompt::Kind::kAuthorization) {
    answer_authorization(false);  // a no-op while an answer is out, like the Deny button
    event->accept();
    return;
  }
  QDialog::keyPressEvent(event);
}

void ApprovalDialog::set_busy(bool busy) {
  busy_ = busy;
  update_prompt_buttons();
}

void ApprovalDialog::set_resolving(bool resolving) {
  resolving_ = resolving;
  update_gate_buttons();
}

void ApprovalDialog::update_prompt_buttons() {
  const bool on = !busy_ && target_->count() > 0;
  approve_->setEnabled(on);
  deny_->setEnabled(on);
  submit_->setEnabled(on);
}

void ApprovalDialog::show_gates(const Gates& gates) {
  gates_->setRowCount(0);
  auto add = [this](const std::string& task, const std::string& status, const Wake* wake) {
    const int row = gates_->rowCount();
    gates_->insertRow(row);
    auto* first = ov::cell(task);
    first->setData(Qt::UserRole, wake ? qs(wake->id) : QString());
    gates_->setItem(row, 0, first);
    auto* status_item = ov::cell(status);
    ov::set_item_tone(status_item, this, status.empty() ? Tone::kNormal : Tone::kWarn);
    gates_->setItem(row, 1, status_item);
    gates_->setItem(row, 2, ov::cell(wake ? wake->id : "no pending wake"));
    gates_->setItem(row, 3, ov::cell(wake ? wake->target_agent : ""));
    auto* reason = ov::cell(wake ? wake->reason : "");
    reason->setToolTip(reason->text());
    gates_->setItem(row, 4, reason);
  };
  for (const GateRow& row : gates.tasks) {
    const std::string label = row.task.title.empty() ? row.task.id : row.task.title + " (" + row.task.id + ")";
    const std::string status = ca_tasks::status_label(row.task.status);
    if (row.wakes.empty()) add(label, status, nullptr);
    for (const Wake& wake : row.wakes) add(label, status, &wake);
  }
  for (const Wake& wake : gates.other_wakes) add("(no workflow task)", "", &wake);
  ov::fit_columns(gates_, 260);
  update_gate_buttons();
}

void ApprovalDialog::show_gated_sends(const std::vector<GateApproval>& rows) {
  const std::string keep = selected_send();
  sends_->setRowCount(static_cast<int>(rows.size()));
  for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
    const auto& r = rows[static_cast<size_t>(i)];
    auto* from = ov::cell(r.from_agent);
    from->setData(Qt::UserRole, qs(r.id));
    sends_->setItem(i, 0, from);
    std::string to;
    for (const std::string& agent : r.to_agents) to += (to.empty() ? "" : ", ") + agent;
    sends_->setItem(i, 1, ov::cell(to));
    sends_->setItem(i, 2, ov::cell(r.is_wake ? "wake" : r.is_task ? "task" : "message"));
    auto* subject = ov::cell(r.subject);
    subject->setToolTip(qs(r.body));
    sends_->setItem(i, 3, subject);
    auto* reason = ov::cell(r.reason);
    reason->setToolTip(reason->text());
    sends_->setItem(i, 4, reason);
    sends_->setItem(i, 5, ov::cell(ca_work::short_time(r.created_at)));
    if (r.id == keep) sends_->selectRow(i);
  }
  ov::fit_columns(sends_, 220);
  update_gate_buttons();
}

void ApprovalDialog::show_oversight(const std::vector<OversightRow>& rows) {
  oversight_->setRowCount(static_cast<int>(rows.size()));
  for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
    const auto& r = rows[static_cast<size_t>(i)];
    oversight_->setItem(i, 0, ov::cell(r.display_name == r.agent_id ? r.agent_id
                                                                     : r.display_name + " (" + r.agent_id + ")"));
    oversight_->setItem(i, 1, ov::cell(r.standing_role.empty() ? "-" : r.standing_role));
    auto* effective = ov::cell(r.effective_role.empty() ? "-" : r.effective_role);
    if (r.effective_role != r.standing_role) ov::set_item_tone(effective, this, Tone::kWarn);
    oversight_->setItem(i, 2, effective);
  }
  ov::fit_columns(oversight_, 260);
}

void ApprovalDialog::set_note(const QString& text, bool error) {
  note_->setText(text);
  ov::set_label_tone(note_, error ? Tone::kError : Tone::kMuted);
  note_->setVisible(!text.isEmpty());
}

std::string ApprovalDialog::selected_target() const { return target_->currentData().toString().toStdString(); }

std::string ApprovalDialog::selected_wake() const {
  const auto rows = gates_->selectionModel()->selectedRows();
  if (rows.isEmpty()) return {};
  const auto* item = gates_->item(rows.front().row(), 0);
  return item ? item->data(Qt::UserRole).toString().toStdString() : std::string();
}

std::string ApprovalDialog::selected_send() const {
  const auto rows = sends_->selectionModel()->selectedRows();
  if (rows.isEmpty()) return {};
  const auto* item = sends_->item(rows.front().row(), 0);
  return item ? item->data(Qt::UserRole).toString().toStdString() : std::string();
}

void ApprovalDialog::update_gate_buttons() {
  const bool wake = !resolving_ && !selected_wake().empty();
  gate_approve_->setEnabled(wake);
  gate_reject_->setEnabled(wake);
  const bool send = !resolving_ && !selected_send().empty();
  send_approve_->setEnabled(send);
  send_reject_->setEnabled(send);
}

}  // namespace rp::dashboard::ca_orchestrate
