// Orchestrate: wake gates, gated sends and OS tool approvals.

#include "screens/ca_orchestrate/ca_orchestrate_screen.hpp"

#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>
#include <utility>

#include "screens/ca_orchestrate/ca_orchestrate_dialogs.hpp"
#include "screens/ca_overview/ca_api_transport.hpp"
#include "screens/ca_overview/ca_tone.hpp"
#include "screens/ca_overview/ca_widgets.hpp"
#include "screens/ca_tasks/ca_widgets.hpp"
#include "screens/ca_terminals/terminal_grid_model.hpp"
#include "screens/server_path/server_path_dialog.hpp"
#include "ui/frame/layout_store.hpp"
#include "screens/ca_orchestrate/ca_orchestrate_screen_detail.hpp"

namespace rp::dashboard::ca_orchestrate {

namespace ov = ca_overview_ops;
using ov::qs;
using detail_ca_orchestrate_screen::kRolesKey;
using detail_ca_orchestrate_screen::kWorkDirKey;
using detail_ca_orchestrate_screen::kMcpKey;
using detail_ca_orchestrate_screen::pill_tone;
using detail_ca_orchestrate_screen::failure;
using detail_ca_orchestrate_screen::failure_tone;

// ---------------------------------------------------------------------------- approvals

void CaOrchestrateWidget::load_gates() {
  struct Batch {
    int left = 4;
    std::vector<ca_tasks::TaskRecord> tasks;
    std::vector<Wake> wakes;
    std::vector<GateApproval> sends;
    std::vector<OversightRow> oversight;
    bool tasks_ok = false;
    bool wakes_ok = false;
    bool sends_ok = false;
    bool oversight_ok = false;
    std::vector<std::string> problems;
  };
  auto batch = std::make_shared<Batch>();
  const int generation = ++gates_generation_;
  auto finish = [this, batch, generation] {
    if (--batch->left > 0) return;
    if (generation != gates_generation_) return;  // a newer batch is out; this list is stale
    // A failed tasks or wakes GET leaves the vectors empty; keep the last good approvals.
    if (batch->tasks_ok && batch->wakes_ok) gates_ = build_gates(batch->tasks, batch->wakes);
    // A decision's buttons come back only once a list asked for after it no longer shows the
    // decided row. A batch that was already out when the decision landed does not count.
    if (resolve_clears_at_ > 0 && generation >= resolve_clears_at_) {
      resolve_clears_at_ = 0;
      set_resolving(false);
    }
    approval_dialog_->show_gates(gates_);
    if (batch->sends_ok) gated_sends_ = batch->sends;
    approval_dialog_->show_gated_sends(gated_sends_);
    if (batch->oversight_ok) oversight_ = std::move(batch->oversight);
    approval_dialog_->show_oversight(oversight_);
    std::string text;
    for (const auto& p : batch->problems) text += (text.empty() ? "" : "\n") + p;
    approval_dialog_->set_note(qs(text), !text.empty());
  };
  send("GET", kGatedTasksPath, "", [batch, finish](const CaReply& reply) {
    std::string error;
    if (!reply.ok()) {
      batch->problems.push_back(failure(reply, "Workflow tasks"));
    } else if (!ca_tasks::parse_task_list(reply.body, batch->tasks, &error)) {
      batch->problems.push_back(error);
    } else {
      batch->tasks_ok = true;
    }
    finish();
  });
  send("GET", kPendingWakesPath, "", [batch, finish](const CaReply& reply) {
    std::string error;
    if (!reply.ok()) {
      batch->problems.push_back(failure(reply, "Pending wakes"));
    } else if (!parse_wakes(reply.body, batch->wakes, &error)) {
      batch->problems.push_back(error);
    } else {
      batch->wakes_ok = true;
    }
    finish();
  });
  send("GET", kPendingGateApprovalsPath, "", [batch, finish](const CaReply& reply) {
    std::string error;
    if (!reply.ok()) {
      batch->problems.push_back(failure(reply, "Gated sends"));
    } else if (!parse_gate_approvals(reply.body, batch->sends, &error)) {
      batch->problems.push_back(error);
    } else {
      batch->sends_ok = true;
    }
    finish();
  });
  send("GET", "/ca/agents", "", [batch, finish](const CaReply& reply) {
    std::string error;
    if (!reply.ok()) {
      batch->problems.push_back(failure(reply, "Oversight roles"));
    } else if (!parse_oversight(reply.body, batch->oversight, &error)) {
      batch->problems.push_back(error);
    } else {
      batch->oversight_ok = true;
    }
    finish();
  });
}

void CaOrchestrateWidget::set_resolving(bool resolving) {
  resolving_ = resolving;
  if (!resolving) resolve_clears_at_ = 0;
  approval_dialog_->set_resolving(resolving);
}

void CaOrchestrateWidget::resolve_wake(const std::string& wake_id, bool approve) {
  if (resolving_) return;
  set_resolving(true);
  send("POST", wake_resolve_path(wake_id), wake_resolve_body(approve), [this](const CaReply& reply) {
    if (!reply.ok()) {
      set_resolving(false);
      approval_dialog_->set_note(qs(failure(reply, "Resolving the gate")), true);
      return;
    }
    resolve_clears_at_ = gates_generation_ + 1;
    load_gates();
  });
}

void CaOrchestrateWidget::resolve_gated_send(const std::string& approval_id, bool approve) {
  if (resolving_) return;
  set_resolving(true);
  send("POST", kGateApprovalResolvePath, gate_approval_resolve_body(approval_id, approve),
       [this](const CaReply& reply) {
         if (!reply.ok()) {
           set_resolving(false);
           approval_dialog_->set_note(qs(failure(reply, "Resolving the gated send")), true);
           return;
         }
         resolve_clears_at_ = gates_generation_ + 1;
         load_gates();
       });
}

void CaOrchestrateWidget::poll_os_tools() {
  if (os_tool_loading_ || !os_tool_busy_.empty()) return;
  os_tool_loading_ = true;
  send("GET", kPendingAuditPath, "", [this](const CaReply& reply) {
    os_tool_loading_ = false;
    if (!os_tool_busy_.empty()) return;  // an approve/reject landed meanwhile; keep its list
    if (!reply.ok()) {
      // A transient failure leaves the last list in place, as the React modal did.
      os_tools_btn_->setToolTip(qs(failure(reply, "Tool approvals")));
      return;
    }
    std::vector<AuditEvent> events;
    if (!parse_audit_events(reply.body, events)) return;
    os_tools_btn_->setToolTip(QString());
    proposals_ = pending_os_tool_proposals(events);
    os_tools_btn_->setText(proposals_.empty() ? QStringLiteral("Tool approvals")
                                              : QStringLiteral("Tool approvals (%1)").arg(proposals_.size()));
    bool fresh = false;
    for (const auto& p : proposals_) fresh = seen_proposals_.insert(p.id).second || fresh;
    if (os_tool_dialog_->isVisible() || fresh) {
      os_tool_dialog_->show_proposals(proposals_, os_tool_busy_);
    }
    // OsToolApprovalModal opened by itself while a proposal was pending; this opens once per new one.
    if (fresh && !os_tool_dialog_->isVisible()) {
      os_tool_auto_opened_ = true;
      os_tool_dialog_->show();
      os_tool_dialog_->raise();
    }
    if (proposals_.empty() && os_tool_auto_opened_ && os_tool_dialog_->isVisible()) os_tool_dialog_->hide();
  });
}

void CaOrchestrateWidget::decide_os_tool(const std::string& audit_id, bool approve) {
  if (!os_tool_busy_.empty()) return;
  if (approve) {
    // An unreadable or unknown proposal is never approved, whatever button sent it.
    const auto it = std::find_if(proposals_.begin(), proposals_.end(),
                                 [&](const OsToolProposal& p) { return p.id == audit_id; });
    if (it == proposals_.end() || !it->unreadable.empty()) {
      os_tool_dialog_->set_error(QStringLiteral("This tool call cannot be approved: its stored command is not "
                                                "readable. Reject it instead."));
      return;
    }
  }
  os_tool_busy_ = audit_id;
  os_tool_dialog_->set_error(QString());
  os_tool_dialog_->show_proposals(proposals_, os_tool_busy_);
  auto done = [this, audit_id](const CaReply& reply) {
    os_tool_busy_.clear();
    if (reply.ok()) {
      proposals_.erase(std::remove_if(proposals_.begin(), proposals_.end(),
                                      [&](const OsToolProposal& p) { return p.id == audit_id; }),
                       proposals_.end());
    } else {
      os_tool_dialog_->set_error(qs(failure(reply, "The tool decision")));
    }
    os_tools_btn_->setText(proposals_.empty() ? QStringLiteral("Tool approvals")
                                              : QStringLiteral("Tool approvals (%1)").arg(proposals_.size()));
    os_tool_dialog_->show_proposals(proposals_, os_tool_busy_);
  };
  if (approve) {
    // Control answers after the command ran, which can outlast the short transport's timeout;
    // a client timeout would leave a pending row that a second click runs again.
    send_long("POST", kOsToolApprovePath, os_tool_approve_body(audit_id), done);
  } else {
    send("POST", quarantine_path(audit_id), "{}", done);
  }
}

}  // namespace rp::dashboard::ca_orchestrate
