// Terminal grid model: launching, closing and arranging panes.

#include "terminal_grid_model.hpp"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <set>

#include "web_harness.hpp"

namespace rp::dashboard::ca_terminals {

// ---- the model --------------------------------------------------------------------------

TerminalGridModel::TerminalGridModel(CaTransport* transport, PtyBackend* pty)
    : transport_(transport), pty_(pty) {}

TerminalGridModel::~TerminalGridModel() {
  std::set<PresenceRegistrar*> registrars{registrar_};
  for (const auto& [leaf_id, registrar] : registered_) {
    registrars.insert(registrar);
    registrar->pane_ended(leaf_id);
  }
  registered_.clear();
  for (PresenceRegistrar* registrar : registrars) registrar->set_note_sink({});
}

void TerminalGridModel::set_presence_registrar(PresenceRegistrar* registrar) {
  registrar_->set_note_sink({});
  registrar_ = registrar ? registrar : &no_registrar_;
  registrar_->set_note_sink([this](const std::string& note) {
    add_note(note);
    changed();
  });
}

void TerminalGridModel::add_note(const std::string& note) {
  if (note.empty()) return;
  if (!message_.empty() && message_.back() != '.') message_ += '.';  // control's detail has no stop
  message_ += message_.empty() ? note : " " + note;
}

void TerminalGridModel::changed() {
  if (on_changed_) on_changed_();
}

void TerminalGridModel::set_message(const std::string& text, Tone tone) {
  message_ = text;
  tone_ = tone;
}

std::string TerminalGridModel::session_for(const std::string& leaf_id) const {
  auto it = terminals_.find(leaf_id);
  return it == terminals_.end() ? std::string() : it->second;
}

unsigned TerminalGridModel::spawn_serial(const std::string& leaf_id) const {
  auto it = spawn_serial_.find(leaf_id);
  return it == spawn_serial_.end() ? 0 : it->second;
}

std::map<std::string, int> TerminalGridModel::harness_counts() const {
  std::map<std::string, int> counts;
  for (const NodePtr& leaf : collect_leaves(layout_)) ++counts[leaf->harness];
  return counts;
}

void TerminalGridModel::launch_harness(const std::string& harness,
                                       const std::string& existing_leaf_id) {
  if (!is_absolute_path(workspace_)) {
    set_error("Set an absolute Workspace Root before launching a harness terminal.");
    changed();
    return;
  }
  const bool new_leaf = existing_leaf_id.empty();
  const std::string leaf_id = new_leaf ? generate_node_id("leaf-" + harness) : existing_leaf_id;
  std::optional<std::string> cwd;
  if (!new_leaf) {
    if (NodePtr leaf = find_leaf(layout_, existing_leaf_id)) cwd = leaf->cwd;
  }
  busy_ = leaf_id;
  set_message("Starting " + display_name(harness) + " terminal…", Tone::kMuted);
  changed();

  if (harness == kShellHarness) {
    EmbeddedLaunch launch;
    launch.harness = harness;
    launch.session_id = terminal_session_id(harness, workspace_, leaf_id);
    const char* shell = std::getenv("SHELL");
    launch.program = !shell_program_.empty() ? shell_program_
                     : (shell && *shell)     ? std::string(shell)
                                             : std::string("/bin/sh");
    launch.cwd = cwd.value_or(workspace_);
    launch.detail = display_name(harness) + " connected.";
    spawn_and_attach(harness, leaf_id, new_leaf, launch, workspace_);
    return;
  }

  if (is_web_harness(harness)) {
    launch_web_harness(harness, leaf_id, new_leaf);
    return;
  }

  const std::string workspace = workspace_;
  transport_->send(
      "POST", "/ca/harness/relaunch/embedded", relaunch_body(harness, workspace, leaf_id, cwd),
      [this, harness, leaf_id, new_leaf, workspace](const CaReply& reply) {
        if (!reply.ok()) {
          busy_.clear();
          set_error(reply_failure(reply, display_name(harness) + " relaunch"));
          changed();
          return;
        }
        auto launch = parse_embedded_launch(reply.body);
        if (!launch || launch->session_id.empty()) {
          busy_.clear();
          set_error("Relaunch did not return an in-app terminal session id.");
          changed();
          return;
        }
        if (launch->program.empty()) {
          busy_.clear();
          set_error("Relaunch did not return a program to run in the terminal.");
          changed();
          return;
        }
        if (launch->detail.empty()) launch->detail = display_name(harness) + " connected.";
        spawn_and_attach(harness, leaf_id, new_leaf, *launch, workspace);
      });
}

void TerminalGridModel::launch_web_harness(const std::string& harness, const std::string& leaf_id,
                                           bool new_leaf) {
  set_message("Starting " + display_name(harness) + " web app…", Tone::kMuted);
  changed();
  const std::string workspace = workspace_;
  transport_->send(
      "POST", kWebStartPath, web_start_body(harness, workspace),
      [this, harness, leaf_id, new_leaf, workspace](const CaReply& reply) {
        if (!reply.ok()) {
          busy_.clear();
          set_error(reply_failure(reply, display_name(harness) + " web start"));
          changed();
          return;
        }
        auto session = parse_web_session(reply.body);
        if (!session || session->url.empty()) {
          busy_.clear();
          set_error("Web harness start did not return a local URL.");
          changed();
          return;
        }
        busy_.clear();
        end_presence(leaf_id);
        if (new_leaf || !find_leaf(layout_, leaf_id)) {
          layout_ = insert_leaf(layout_, harness, {}, {}, leaf_id).tree;
        }
        LeafPatch patch;
        patch.kind = std::string(kWebAppKind);
        patch.url = session->url;
        if (session->port > 0) patch.port = session->port;
        layout_ = stamp_leaf(layout_, leaf_id, patch);
        set_message(session->detail.empty() ? display_name(harness) + " connected." : session->detail,
                    Tone::kOk);
        if (registers_presence(harness) && session->pid > 0) {
          registered_[leaf_id] = registrar_;
          add_note(registrar_->pane_started({leaf_id, harness, workspace, leaf_id, leaf_id, session->pid}));
        }
        changed();
      });
}

void TerminalGridModel::stop_web_harness_if_last(const std::string& harness,
                                                 const std::string& closing_leaf_id) {
  if (!is_web_harness(harness) || !is_absolute_path(workspace_)) return;
  for (const NodePtr& leaf : collect_leaves(layout_)) {
    if (leaf->id != closing_leaf_id && leaf->harness == harness) return;
  }
  transport_->send("POST", kWebStopPath, web_stop_body(harness, workspace_), [](const CaReply&) {});
}

void TerminalGridModel::end_presence(const std::string& leaf_ref) {
  auto it = registered_.find(leaf_ref);
  if (it == registered_.end()) return;
  const std::string leaf_id = it->first;  // a copy: `leaf_ref` may be the key erased below
  PresenceRegistrar* registrar = it->second;
  registered_.erase(it);
  registrar->pane_ended(leaf_id);
}

void TerminalGridModel::spawn_and_attach(const std::string& harness, const std::string& leaf_id,
                                         bool new_leaf, const EmbeddedLaunch& launch,
                                         const std::string& workspace) {
  SpawnSpec spec{launch.program, launch.args, launch.cwd, launch.rows, launch.cols};
  end_presence(leaf_id);  // a restart replaces the leaf's process (spawn kills the old one)
  const SpawnResult spawned = pty_->spawn(launch.session_id, spec);
  busy_.clear();
  if (!spawned.ok) {
    set_error(spawned.error);
    changed();
    return;
  }
  terminals_[leaf_id] = launch.session_id;
  ++spawn_serial_[leaf_id];
  if (new_leaf || !find_leaf(layout_, leaf_id)) {
    layout_ = insert_leaf(layout_, harness, {}, {}, leaf_id).tree;
  }
  set_message(launch.detail, Tone::kOk);
  if (registers_presence(harness)) {
    // Presence (plan §3): the registrar decides; the default registers nothing and says so.
    // A note that comes back during the call (a synchronous reply) lands through the sink.
    registered_[leaf_id] = registrar_;
    add_note(registrar_->pane_started(
        {leaf_id, harness, workspace, launch.session_id,
         launch.resumed_session_id.value_or(launch.session_id), static_cast<long>(spawned.pid)}));
  }
  changed();
}

void TerminalGridModel::launch_llamacpp(const std::string& model_path_raw,
                                        const std::string& port_text,
                                        std::function<void(bool)> done) {
  auto finish = [done](bool ok) {
    if (done) done(ok);
  };
  if (llama_launching_) return finish(false);
  std::string model_path = model_path_raw;
  model_path.erase(0, model_path.find_first_not_of(" \t\r\n"));
  model_path.erase(model_path.find_last_not_of(" \t\r\n") + 1);
  if (model_path.empty()) {
    set_error("A model file path is required.");
    changed();
    return finish(false);
  }
  char* end = nullptr;
  const double port_value = std::strtod(port_text.c_str(), &end);
  const bool port_ok = !port_text.empty() && end && *end == '\0' && std::isfinite(port_value) &&
                       std::floor(port_value) == port_value && port_value >= 1 && port_value <= 65535;
  if (!port_ok) {
    set_error("Port must be an integer from 1 to 65535.");
    changed();
    return finish(false);
  }
  const int port = static_cast<int>(port_value);
  llama_launching_ = true;
  const std::string leaf_id = generate_node_id(std::string("leaf-") + kLlamaCppHarness);
  const std::string session_id = terminal_session_id(kLlamaCppHarness, workspace_, leaf_id);
  busy_ = leaf_id;
  set_message("Starting llama.cpp server…", Tone::kMuted);
  changed();
  transport_->send(
      "POST", "/ca/llamacpp/launch", llamacpp_launch_body(session_id, model_path, port, workspace_),
      [this, leaf_id, session_id, model_path, port, finish](const CaReply& reply) {
        llama_launching_ = false;
        busy_.clear();
        if (!reply.ok()) {
          const bool missing = ca_overview_ops::is_not_available(reply);
          set_message(reply_failure(reply, "llama.cpp launch"), missing ? Tone::kMuted : Tone::kError);
          changed();
          return finish(false);
        }
        auto outcome = parse_llamacpp_launch(reply.body);
        if (!outcome || outcome->first != session_id) {
          set_error("llama.cpp launch did not return a terminal session id.");
          changed();
          return finish(false);
        }
        terminals_[leaf_id] = session_id;
        layout_ = insert_leaf(layout_, kLlamaCppHarness, {}, {}, leaf_id).tree;
        LeafPatch patch;
        patch.port = port;
        patch.model_path = model_path;
        layout_ = stamp_leaf(layout_, leaf_id, patch);
        const std::string base = outcome->second.empty() ? llamacpp_base_url(port) : outcome->second;
        set_message("llama.cpp listening at " + base, Tone::kOk);
        changed();
        finish(true);
      });
}

void TerminalGridModel::add_browser_pane() {
  const std::string leaf_id = generate_node_id("leaf-browser");
  layout_ = insert_leaf(layout_, kBrowserHarness, {}, {}, leaf_id).tree;
  LeafPatch patch;
  patch.kind = std::string("browser");
  patch.url = std::string(kDeepSeekGuiHome);
  layout_ = stamp_leaf(layout_, leaf_id, patch);
  set_message("DeepSeek GUI pane added.", Tone::kOk);
  changed();
}

void TerminalGridModel::set_browser_url(const std::string& leaf_id, const std::string& url) {
  if (!layout_) return;
  LeafPatch patch;
  patch.url = url;
  layout_ = stamp_leaf(layout_, leaf_id, patch);
  changed();
}

void TerminalGridModel::close_pane(const std::string& leaf_id) {
  NodePtr leaf = find_leaf(layout_, leaf_id);
  const std::string harness = leaf ? leaf->harness : std::string();
  auto it = terminals_.find(leaf_id);
  if (it != terminals_.end()) {
    if (leaf && leaf->harness != kLlamaCppHarness && !is_web_harness(leaf->harness)) {
      pty_->kill(it->second);
    }
    terminals_.erase(it);
  }
  end_presence(leaf_id);
  spawn_serial_.erase(leaf_id);
  stop_web_harness_if_last(harness, leaf_id);
  layout_ = remove_leaf(layout_, leaf_id);
  if (maximized_ == leaf_id) maximized_.clear();
  changed();
}

void TerminalGridModel::reset_grid() {
  std::set<std::string> web;
  for (const NodePtr& leaf : collect_leaves(layout_)) {
    auto it = terminals_.find(leaf->id);
    if (it != terminals_.end() && leaf->harness != kLlamaCppHarness && !is_web_harness(leaf->harness)) {
      pty_->kill(it->second);
    }
    if (is_web_harness(leaf->harness)) web.insert(leaf->harness);
  }
  terminals_.clear();
  spawn_serial_.clear();
  while (!registered_.empty()) end_presence(registered_.begin()->first);
  if (is_absolute_path(workspace_)) {
    for (const std::string& harness : web) {
      transport_->send("POST", kWebStopPath, web_stop_body(harness, workspace_), [](const CaReply&) {});
    }
  }
  layout_.reset();
  maximized_.clear();
  set_message("All grid panes closed.", Tone::kOk);
  changed();
}

void TerminalGridModel::toggle_maximize(const std::string& leaf_id) {
  maximized_ = maximized_ == leaf_id ? std::string() : leaf_id;
  changed();
}

void TerminalGridModel::restore_grid() {
  maximized_.clear();
  changed();
}

void TerminalGridModel::resize_split(const std::string& split_id, double ratio) {
  if (!layout_) return;
  layout_ = ca_terminals::resize_split(layout_, split_id, ratio);
  changed();
}

void TerminalGridModel::drop(const std::string& source, const std::string& target, DropEdge zone) {
  if (!layout_) return;
  layout_ = zone == DropEdge::kCenter ? swap_leaves(layout_, source, target)
                                      : move_leaf(layout_, source, target, zone);
  changed();
}

void TerminalGridModel::note_exit(const std::string& leaf_id, const std::string& detail) {
  end_presence(leaf_id);
  NodePtr leaf = find_leaf(layout_, leaf_id);
  const std::string name = display_name(leaf ? leaf->harness : leaf_id);
  set_message(name + " exit: " + detail, Tone::kMuted);
  changed();
}

}  // namespace rp::dashboard::ca_terminals
