// Orchestrate: task runs and their events, harness interfaces and llama.cpp jobs.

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

namespace {

constexpr int kEventRetryMs = 5000;
constexpr int kEventIdleMs = 1000;

}  // namespace

// ---------------------------------------------------------------------------- runs and events

void CaOrchestrateWidget::run_task() {
  if (run_.live()) {
    set_note(run_note_, "A task from this screen is still running; cancel it or wait for it to end.", Tone::kWarn);
    return;
  }
  RunForm form{read_roles(), work_dir_->text().trimmed().toStdString(), mcp_edit_->toPlainText().toStdString(),
               task_edit_->toPlainText().toStdString()};
  const std::string refusal = check_run_form(form);
  if (!refusal.empty()) {
    set_note(run_note_, refusal, Tone::kError);
    return;
  }
  save_form();
  const std::string task_id = make_task_id(now_ms_(), ++task_serial_);
  const std::string body = run_body(form, task_id);
  auto post = [this, task_id, body] {
    run_.begin(task_id, task_edit_->toPlainText().toStdString());
    update_run_view();
    schedule_poll(0);
    send_long("POST", "/ca/run", body, [this, task_id](const CaReply& reply) {
      if (run_.task_id() != task_id) return;
      run_.on_run_reply(reply);
      update_run_view();
    });
  };
  if (cursor_.next >= 0) {
    post();
    return;
  }
  // Learn where "now" is first, so the run's own events are not missed.
  send("GET", events_path(cursor_, 0), "", [this, post](const CaReply& reply) {
    if (cursor_.next < 0) {
      const PollResult result = apply_events_reply(cursor_, reply);
      if (result.outcome == PollOutcome::kError || cursor_.next < 0) {
        set_note(run_note_,
                 result.error.empty() ? "The event stream did not start; the task was not launched."
                                      : result.error,
                 failure_tone(reply));
        return;
      }
    }
    post();
  });
}

void CaOrchestrateWidget::cancel_run() {
  if (!run_.live()) return;
  if (cancel_busy_) return;
  const std::string task_id = run_.task_id();
  cancel_busy_ = true;
  sync_task_busy();
  send("POST", "/ca/run/cancel", cancel_body(task_id), [this, task_id](const CaReply& reply) {
    cancel_busy_ = false;
    sync_task_busy();
    if (run_.task_id() != task_id) return;
    if (reply.ok()) {
      run_.on_cancel_sent();
    } else {
      set_note(run_note_, failure(reply, "Cancel"), failure_tone(reply));
    }
    update_run_view();
  });
}

void CaOrchestrateWidget::sync_task_busy() {
  task_dialog_->set_busy(input_busy_ || cancel_busy_);
  approval_dialog_->set_busy(input_busy_);
}

void CaOrchestrateWidget::send_input(const std::string& task_id, const std::string& text) {
  // control's input channel holds one answer (task_state.py InputChannel); a second one sent
  // now would be read as the answer to the task's next question.
  if (input_busy_) return;
  input_busy_ = true;
  sync_task_busy();
  send("POST", "/ca/run/input", input_body(task_id, text), [this, task_id](const CaReply& reply) {
    input_busy_ = false;
    sync_task_busy();
    if (reply.ok()) {
      if (task_id == run_.task_id()) run_.on_input_sent();
      approval_dialog_->set_note(QString(), false);
      approval_dialog_->answer_edit()->clear();
      task_dialog_->input_edit()->clear();
      shown_revision_ = -1;
    } else {
      const std::string text = failure(reply, "Sending input");
      approval_dialog_->set_note(qs(text), true);
      set_note(run_note_, text, failure_tone(reply));
    }
    update_run_view();
  });
}

void CaOrchestrateWidget::schedule_poll(int ms) {
  if (polling_) return;
  if (!poll_timer_->isActive() || ms < poll_timer_->remainingTime()) poll_timer_->start(ms);
}

void CaOrchestrateWidget::poll_events_now() {
  if (polling_) return;
  polling_ = true;
  const int generation = event_generation_;
  const EventCursor asked = cursor_;
  const int wait = cursor_.next < 0 ? 0 : event_wait_;
  send_long("GET", events_path(cursor_, wait), "", [this, generation, asked](const CaReply& reply) {
    if (generation != event_generation_) return;
    polling_ = false;
    if (asked.next != cursor_.next || asked.boot != cursor_.boot) {
      // run_task's own "now" read moved the cursor while this one was out. This reply was
      // asked from the old cursor; applying it could skip the run's first events.
      if (active_ || run_.live()) schedule_poll(0);
      return;
    }
    const PollResult result = apply_events_reply(cursor_, reply);
    on_events(result);
    if (!active_ && !run_.live()) return;
    int delay = 0;
    if (result.outcome == PollOutcome::kError) delay = kEventRetryMs;
    if (result.outcome == PollOutcome::kEvents && result.events.empty()) delay = kEventIdleMs;
    schedule_poll(delay);
  });
}

void CaOrchestrateWidget::on_events(const PollResult& result) {
  if (result.outcome == PollOutcome::kError) {
    show_problem(result.error);
    return;
  }
  show_problem({});
  if (result.outcome == PollOutcome::kReset && run_.live()) {
    set_note(run_note_, "CA control's event stream restarted; some progress of this run may be missing.",
             Tone::kWarn);
  }
  for (const BusEvent& event : result.events) {
    run_.on_event(event);
    live_tasks_.on_event(event);
  }
  update_run_view();
}

void CaOrchestrateWidget::update_run_view() {
  const bool live = run_.live();
  run_btn_->setEnabled(!live);
  cancel_btn_->setEnabled(live && run_.phase() != RunPhase::kCancelling);
  ca_work::set_pill(run_pill_, qs(phase_label(run_.phase())), pill_tone(phase_tone(run_.phase())));
  if (run_.revision() != shown_revision_) {
    shown_revision_ = run_.revision();
    std::string note;
    Tone tone = Tone::kMuted;
    switch (run_.phase()) {
      case RunPhase::kIdle:
        note = "No task has been run from this screen yet.";
        break;
      case RunPhase::kRunning:
      case RunPhase::kCancelling:
        note = "Task " + run_.task_id() + ": " + std::to_string(run_.log().size()) + " events.";
        if (run_.prompt().kind != Prompt::Kind::kNone) {
          note += " Waiting for your answer in Approvals.";
          tone = Tone::kWarn;
        }
        break;
      case RunPhase::kFinished:
        note = "Task " + run_.task_id() + " finished.";
        tone = Tone::kOk;
        break;
      case RunPhase::kFailed:
        note = "Task " + run_.task_id() + " failed: " + run_.error();
        tone = Tone::kError;
        break;
      case RunPhase::kCancelled:
        note = "Task " + run_.task_id() + " was cancelled.";
        tone = Tone::kWarn;
        break;
    }
    set_note(run_note_, note, tone);
    if (task_dialog_->isVisible()) task_dialog_->show_run(run_);
  }
  const Prompt& prompt = run_.prompt();
  approval_dialog_->show_prompt(prompt, live ? run_.task_id() : std::string(), live_tasks_.ids());
  approvals_btn_->setText(prompt.kind != Prompt::Kind::kNone ? QStringLiteral("Approvals (1 waiting)")
                                                            : QStringLiteral("Approvals"));
  // ApprovalPanel was a modal that opened by itself; this dialog does too, once per prompt.
  if (prompt.kind != Prompt::Kind::kNone && prompt.kind != shown_prompt_) open_approval_dialog();
  shown_prompt_ = prompt.kind;
}

void CaOrchestrateWidget::open_task_dialog() {
  task_dialog_->show_run(run_);
  task_dialog_->show();
  task_dialog_->raise();
}

void CaOrchestrateWidget::open_approval_dialog() {
  load_gates();
  approval_dialog_->show();
  approval_dialog_->raise();
}

void CaOrchestrateWidget::open_os_tool_dialog() {
  os_tool_auto_opened_ = false;
  os_tool_dialog_->show_proposals(proposals_, os_tool_busy_);
  os_tool_dialog_->show();
  os_tool_dialog_->raise();
  poll_os_tools();
}

// ---------------------------------------------------------------------------- harness and llama.cpp

void CaOrchestrateWidget::load_sessions() {
  send("GET", "/ca/harness/sessions", "", [this](const CaReply& reply) {
    // A start or stop result stays until the next action; only the list's own notes change.
    const bool own_note = harness_note_->isHidden() || harness_note_->property("from_list").toBool();
    auto list_note = [this, own_note](const std::string& text, Tone tone) {
      if (!own_note) return;
      set_note(harness_note_, text, tone);
      harness_note_->setProperty("from_list", true);
    };
    if (!reply.ok()) {
      list_note(failure(reply, "Harness sessions"), failure_tone(reply));
      return;
    }
    std::string error;
    if (!parse_harness_sessions(reply.body, sessions_, &error)) {
      list_note(error, Tone::kError);
      return;
    }
    const auto rows = sessions_for(sessions_, work_dir_->text().trimmed().toStdString());
    sessions_table_->setRowCount(static_cast<int>(rows.size()));
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
      const auto& s = rows[static_cast<size_t>(i)];
      sessions_table_->setItem(i, 0, ov::cell(s.harness));
      sessions_table_->setItem(i, 1, ov::cell(s.mode));
      auto* state = ov::cell(s.state);
      ov::set_item_tone(state, this, s.state == "live" ? Tone::kOk : Tone::kMuted);
      sessions_table_->setItem(i, 2, state);
      std::string pid = s.managed_pid ? std::to_string(*s.managed_pid) : "-";
      if (s.managed_pid && s.pid_alive == false) pid += " (gone)";
      sessions_table_->setItem(i, 3, ov::num_cell(pid));
      sessions_table_->setItem(i, 4, ov::cell(ca_work::short_time(s.registered_at)));
      sessions_table_->setItem(i, 5, ov::cell(s.disk_session_id));
    }
    ov::fit_columns(sessions_table_, 220);
    list_note(rows.empty() ? "No harness session is registered for this workspace." : "", Tone::kMuted);
  });
}

void CaOrchestrateWidget::start_harness() {
  harness_note_->setProperty("from_list", false);
  const std::string harness = harness_box_->currentText().toStdString();
  const std::string workspace = work_dir_->text().trimmed().toStdString();
  const std::string disk = disk_id_->text().toStdString();
  const std::string refusal = check_managed_start(harness, workspace, disk);
  if (!refusal.empty()) {
    set_note(harness_note_, refusal, Tone::kError);
    return;
  }
  harness_start_->setEnabled(false);
  send("POST", "/ca/harness/managed/start", managed_start_body(harness, workspace, disk),
       [this](const CaReply& reply) {
         harness_start_->setEnabled(true);
         if (!reply.ok()) {
           set_note(harness_note_, failure(reply, "Start managed"), failure_tone(reply));
           return;
         }
         const HarnessOutcome outcome = parse_start_outcome(reply.body);
         set_note(harness_note_, outcome.detail.empty() ? "Started." : outcome.detail,
                  outcome.started ? Tone::kOk : Tone::kError);
         if (outcome.started) disk_id_->clear();
         load_sessions();
       });
}

void CaOrchestrateWidget::stop_harness() {
  harness_note_->setProperty("from_list", false);
  const std::string harness = harness_box_->currentText().toStdString();
  const std::string workspace = work_dir_->text().trimmed().toStdString();
  if (!ca_terminals::is_absolute_path(workspace)) {
    set_note(harness_note_, "Set an absolute Workspace Root before stopping a harness.", Tone::kError);
    return;
  }
  send("POST", "/ca/harness/managed/stop", managed_stop_body(harness, workspace), [this](const CaReply& reply) {
    if (!reply.ok()) {
      set_note(harness_note_, failure(reply, "Stop managed"), failure_tone(reply));
      return;
    }
    const HarnessOutcome outcome = parse_stop_outcome(reply.body);
    set_note(harness_note_, outcome.detail.empty() ? "Stopped." : outcome.detail, Tone::kOk);
    load_sessions();
  });
}

void CaOrchestrateWidget::load_llama_jobs() {
  send("GET", "/ca/llamacpp/jobs", "", [this](const CaReply& reply) {
    if (!reply.ok()) {
      set_note(llama_note_, failure(reply, "llama.cpp jobs"), failure_tone(reply));
      llama_note_->setProperty("from_list", true);
      return;
    }
    std::string error;
    if (!parse_llama_jobs(reply.body, jobs_, &error)) {
      set_note(llama_note_, error, Tone::kError);
      return;
    }
    llama_table_->setRowCount(static_cast<int>(jobs_.size()));
    for (int i = 0; i < static_cast<int>(jobs_.size()); ++i) {
      const auto& j = jobs_[static_cast<size_t>(i)];
      llama_table_->setItem(i, 0, ov::cell(j.session_id));
      llama_table_->setItem(i, 1, ov::cell(j.base_url));
      llama_table_->setItem(i, 2, ov::num_cell(j.pid ? std::to_string(*j.pid) : "-"));
      auto* state = ov::cell(j.running ? "running" : "exited");
      ov::set_item_tone(state, this, j.running ? Tone::kOk : Tone::kMuted);
      llama_table_->setItem(i, 3, state);
      llama_table_->setItem(i, 4, ov::num_cell(j.exit_code ? std::to_string(*j.exit_code) : "-"));
    }
    ov::fit_columns(llama_table_, 320);
    llama_stop_->setEnabled(!jobs_.empty());
    // A launch or stop result stays; the list's own note says when there is nothing to show.
    if (llama_note_->isHidden() || llama_note_->property("from_list").toBool()) {
      set_note(llama_note_, jobs_.empty() ? "No llama.cpp jobs. Launch one above." : "", Tone::kMuted);
      llama_note_->setProperty("from_list", true);
    }
  });
}

void CaOrchestrateWidget::launch_llama() {
  llama_note_->setProperty("from_list", false);
  const std::string model = llama_model_->text().trimmed().toStdString();
  const std::string workspace = work_dir_->text().trimmed().toStdString();
  if (!ca_terminals::is_absolute_path(model)) {
    set_note(llama_note_, "Give the absolute path of the model file.", Tone::kError);
    return;
  }
  const auto port = parse_port(llama_port_->text().toStdString());
  if (!port) {
    set_note(llama_note_, "The port must be a number from 1 to 65535.", Tone::kError);
    return;
  }
  const std::string session_id = ca_terminals::terminal_session_id(
      ca_terminals::kLlamaCppHarness, workspace, "orchestrate-" + std::to_string(*port));
  llama_launch_->setEnabled(false);
  send("POST", "/ca/llamacpp/launch", ca_terminals::llamacpp_launch_body(session_id, model, *port, workspace),
       [this, port](const CaReply& reply) {
         llama_launch_->setEnabled(true);
         if (!reply.ok()) {
           set_note(llama_note_, failure(reply, "llama.cpp launch"), failure_tone(reply));
           return;
         }
         const auto outcome = ca_terminals::parse_llamacpp_launch(reply.body);
         const std::string base = outcome && !outcome->second.empty() ? outcome->second
                                                                      : ca_terminals::llamacpp_base_url(*port);
         set_note(llama_note_, "llama.cpp listening at " + base, Tone::kOk);
         load_llama_jobs();
       });
}

void CaOrchestrateWidget::stop_llama() {
  llama_note_->setProperty("from_list", false);
  const auto rows = llama_table_->selectionModel()->selectedRows();
  if (rows.isEmpty() || rows.front().row() >= static_cast<int>(jobs_.size())) {
    set_note(llama_note_, "Select the job to stop.", Tone::kMuted);
    return;
  }
  const std::string id = jobs_[static_cast<size_t>(rows.front().row())].session_id;
  send("POST", "/ca/llamacpp/stop", llama_stop_body(id), [this](const CaReply& reply) {
    if (!reply.ok()) {
      set_note(llama_note_, failure(reply, "llama.cpp stop"), failure_tone(reply));
      return;
    }
    set_note(llama_note_, "Stopped.", Tone::kOk);
    load_llama_jobs();
  });
}

}  // namespace rp::dashboard::ca_orchestrate
