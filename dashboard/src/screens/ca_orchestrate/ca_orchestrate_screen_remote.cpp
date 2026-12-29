// Orchestrate: the Remote tab's listeners, endpoint and chat platforms.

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

QLabel* CaOrchestrateWidget::remote_note(const std::string& platform) const {
  const auto it = remote_boxes_.find(platform);
  return it == remote_boxes_.end() ? nullptr : it->second.note;
}

QTableWidget* CaOrchestrateWidget::remote_table(const std::string& platform) const {
  const auto it = remote_boxes_.find(platform);
  return it == remote_boxes_.end() ? nullptr : it->second.table;
}

QPushButton* CaOrchestrateWidget::remote_toggle(const std::string& platform) const {
  const auto it = remote_boxes_.find(platform);
  return it == remote_boxes_.end() ? nullptr : it->second.toggle;
}

QPushButton* CaOrchestrateWidget::remote_pair(const std::string& platform) const {
  const auto it = remote_boxes_.find(platform);
  return it == remote_boxes_.end() ? nullptr : it->second.pair;
}

QPushButton* CaOrchestrateWidget::remote_unbind(const std::string& platform) const {
  const auto it = remote_boxes_.find(platform);
  return it == remote_boxes_.end() ? nullptr : it->second.unbind;
}

QLineEdit* CaOrchestrateWidget::discord_channel_edit() const {
  const auto it = remote_boxes_.find(kDiscord);
  return it == remote_boxes_.end() ? nullptr : it->second.channel;
}

QLabel* CaOrchestrateWidget::remote_runner(const std::string& platform) const {
  const auto it = remote_boxes_.find(platform);
  return it == remote_boxes_.end() ? nullptr : it->second.runner;
}

// ---------------------------------------------------------------------------- Remote tab

void CaOrchestrateWidget::show_listeners_unknown() {
  for (auto* pill : {tcp_pill_, a2a_pill_}) ca_work::set_pill(pill, QStringLiteral("Unknown"), QStringLiteral("muted"));
  tcp_status_->setText(QString::fromLatin1(kListenerUnknown));
  a2a_status_->setText(QString::fromLatin1(kListenerUnknown));
}

void CaOrchestrateWidget::load_listeners() {
  send("GET", kListenersPath, "", [this](const CaReply& reply) {
    listeners_known_ = reply.ok();
    // Without the state the toggles cannot tell start from stop.
    if (!reply.ok()) {
      tcp_btn_->setEnabled(false);
      a2a_btn_->setEnabled(false);
      show_listeners_unknown();
      set_note(listeners_note_, failure(reply, "Listener status"), failure_tone(reply));
      return;
    }
    if (!parse_listeners(reply.body, listeners_)) {
      listeners_known_ = false;
      tcp_btn_->setEnabled(false);
      a2a_btn_->setEnabled(false);
      show_listeners_unknown();
      set_note(listeners_note_, "Listener status: the reply is not a JSON object", Tone::kError);
      return;
    }
    tcp_btn_->setEnabled(true);
    a2a_btn_->setEnabled(true);
    set_note(listeners_note_, {}, Tone::kMuted);
    auto show = [](QPushButton* pill, QLabel* status, QPushButton* toggle, const ListenerState& s,
                   const QString& start, const QString& stop) {
      ca_work::set_pill(pill, s.running ? QStringLiteral("Listening") : QStringLiteral("Stopped"),
                        s.running ? QStringLiteral("ok") : QStringLiteral("muted"));
      status->setText(qs(listener_status(s)));
      toggle->setText(s.running ? stop : start);
    };
    show(tcp_pill_, tcp_status_, tcp_btn_, listeners_.tcp, QStringLiteral("Start server"),
         QStringLiteral("Stop server"));
    if (listeners_.tcp.running && listeners_.tcp.connections > 0) {
      tcp_status_->setText(tcp_status_->text() +
                           QStringLiteral(" (%1 connected)").arg(static_cast<qlonglong>(listeners_.tcp.connections)));
    }
    show(a2a_pill_, a2a_status_, a2a_btn_, listeners_.a2a, QStringLiteral("Start A2A"), QStringLiteral("Stop A2A"));
  });
  send("GET", kListenersIpPath, "", [this](const CaReply& reply) {
    const std::string ip = reply.ok() ? parse_address(reply.body) : std::string();
    server_ip_->setText(ip.empty() ? QString() : QStringLiteral("LAN %1").arg(qs(ip)));
    server_ip_->setToolTip(reply.ok() ? QString() : qs(failure(reply, "The server address")));
  });
}

void CaOrchestrateWidget::toggle_tcp() {
  if (!listeners_known_) return;
  const bool stop = listeners_.tcp.running;
  tcp_btn_->setEnabled(false);
  send("POST", stop ? kTcpStopPath : kTcpStartPath, "{}", [this, stop](const CaReply& reply) {
    tcp_btn_->setEnabled(true);
    if (!reply.ok()) {
      tcp_status_->setText(qs((stop ? "Error stopping server: " : "Error: ") + failure(reply, "The TCP server")));
      set_note(listeners_note_, failure(reply, "The TCP server"), failure_tone(reply));
      return;
    }
    load_listeners();
  });
}

void CaOrchestrateWidget::toggle_a2a() {
  if (!listeners_known_) return;
  const bool stop = listeners_.a2a.running;
  std::optional<int> port;
  if (!stop && !a2a_port_->text().trimmed().isEmpty()) {
    port = parse_port(a2a_port_->text().toStdString());
    if (!port) {
      set_note(listeners_note_, "The A2A port must be a number from 1 to 65535.", Tone::kError);
      return;
    }
  }
  const std::string body = stop ? "{}" : a2a_start_body(a2a_bind_->text().trimmed().toStdString(), port);
  a2a_btn_->setEnabled(false);
  send("POST", stop ? kA2aStopPath : kA2aStartPath, body, [this](const CaReply& reply) {
    a2a_btn_->setEnabled(true);
    if (!reply.ok()) {
      // A disabled A2A is a 409 with control's text (orchestration.a2a_enabled is off).
      set_note(listeners_note_, failure(reply, "The A2A listener"), failure_tone(reply));
      return;
    }
    load_listeners();
  });
}

void CaOrchestrateWidget::set_endpoint_link_available(bool available) {
  endpoint_link_available_ = available;
  endpoint_connect_->setEnabled(available);
  endpoint_disconnect_->setEnabled(available);
  endpoint_check_->setEnabled(available);
}

void CaOrchestrateWidget::probe_endpoint_link() {
  send("GET", kEndpointProbePath, "", [this](const CaReply& reply) {
    if (ov::is_not_available(reply)) {
      set_endpoint_link_available(false);
      set_note(endpoint_note_, failure(reply, "The endpoint link"), failure_tone(reply));
      return;
    }
    if (reply.status <= 0) {
      set_endpoint_link_available(false);
      set_note(endpoint_note_, failure(reply, "The endpoint link"), failure_tone(reply));
      return;
    }
    // Any answer from the route itself (400 for the missing query, 403 for a non-overseer).
    set_endpoint_link_available(true);
    if (reply.status == 403) {
      set_note(endpoint_note_, failure(reply, "The endpoint link"), failure_tone(reply));
    } else if (endpoint_note_->text().contains(QStringLiteral("not available"))) {
      set_note(endpoint_note_, {}, Tone::kMuted);
    }
  });
}

void CaOrchestrateWidget::endpoint_link(bool connect_it) {
  const std::string endpoint = endpoint_edit_->text().trimmed().toStdString();
  if (endpoint.empty()) {
    set_note(endpoint_note_, "Enter the endpoint address first.", Tone::kError);
    return;
  }
  send("POST", connect_it ? kEndpointConnectPath : kEndpointDisconnectPath, endpoint_body(endpoint),
       [this](const CaReply& reply) {
         if (!reply.ok()) {
           if (ov::is_not_available(reply)) set_endpoint_link_available(false);
           set_note(endpoint_note_, failure(reply, "The endpoint link"), failure_tone(reply));
           return;
         }
         EndpointLink link;
         if (!parse_endpoint_link(reply.body, link)) {
           set_note(endpoint_note_, "The endpoint link: the reply is not an EndpointLink", Tone::kError);
           return;
         }
         if (link.owns_process) {
           set_note(endpoint_note_,
                    "This endpoint is an external service. Connect does not take ownership of a process.",
                    Tone::kError);
           return;
         }
         endpoint_edit_->setText(qs(link.endpoint));
         const bool connected = link.state != "disconnected";
         ca_work::set_pill(endpoint_pill_, connected ? QStringLiteral("Connected") : QStringLiteral("Disconnected"),
                           connected ? QStringLiteral("ok") : QStringLiteral("muted"));
         set_note(endpoint_note_, {}, Tone::kMuted);
       });
}

void CaOrchestrateWidget::check_endpoint() {
  const std::string endpoint = endpoint_edit_->text().trimmed().toStdString();
  if (endpoint.empty()) {
    set_note(endpoint_note_, "Enter the endpoint address first.", Tone::kError);
    return;
  }
  endpoint_check_->setEnabled(false);
  // EndpointLinkField's Check always asks as "connected": it probes the address whatever the
  // link state (a "disconnected" ask is answered not_probed without a request).
  send("GET", health_path(endpoint, "connected"), "", [this](const CaReply& reply) {
    endpoint_check_->setEnabled(endpoint_link_available_);
    if (!reply.ok()) {
      if (ov::is_not_available(reply)) set_endpoint_link_available(false);
      set_note(endpoint_note_, failure(reply, "The endpoint check"), failure_tone(reply));
      return;
    }
    EndpointHealth health;
    if (!parse_endpoint_health(reply.body, health)) {
      set_note(endpoint_note_, "The endpoint check: the reply is not an EndpointHealth", Tone::kError);
      return;
    }
    std::string text = health_label(health);
    if (health.status) text += " (HTTP " + std::to_string(*health.status) + ")";
    ca_work::set_pill(endpoint_pill_, qs(text), pill_tone(health_tone(health)));
    set_note(endpoint_note_, health.message, health_tone(health));
  });
}

void CaOrchestrateWidget::load_key_status() {
  const std::string endpoint = endpoint_edit_->text().trimmed().toStdString();
  if (endpoint.empty()) {
    key_status_->setText(QStringLiteral("No endpoint"));
    ov::set_label_tone(key_status_, Tone::kMuted);
    return;
  }
  send("GET", credential_status_path(endpoint), "", [this](const CaReply& reply) {
    const auto is_set = reply.ok() ? parse_credential_status(reply.body) : std::nullopt;
    key_status_->setText(!is_set ? QStringLiteral("Key status unknown")
                                 : *is_set ? QStringLiteral("API key saved") : QStringLiteral("No API key saved"));
    ov::set_label_tone(key_status_, is_set && *is_set ? Tone::kOk : Tone::kMuted);
    if (!reply.ok()) key_status_->setToolTip(qs(failure(reply, "The API key status")));
  });
}

void CaOrchestrateWidget::save_key(bool clear) {
  const std::string endpoint = endpoint_edit_->text().trimmed().toStdString();
  if (endpoint.empty()) {
    set_note(endpoint_note_, "Enter the endpoint address first.", Tone::kError);
    return;
  }
  const std::string body = clear ? endpoint_body(endpoint)
                                 : credential_set_body(endpoint, api_key_->text().toStdString());
  send("POST", clear ? kEndpointCredentialClearPath : kEndpointCredentialSetPath, body,
       [this](const CaReply& reply) {
         if (!reply.ok()) {
           set_note(endpoint_note_, failure(reply, "The API key"), failure_tone(reply));
           return;
         }
         api_key_->clear();
         const auto is_set = parse_credential_status(reply.body);
         key_status_->setText(is_set && *is_set ? QStringLiteral("API key saved") : QStringLiteral("No API key saved"));
         ov::set_label_tone(key_status_, is_set && *is_set ? Tone::kOk : Tone::kMuted);
         set_note(endpoint_note_, {}, Tone::kMuted);
       });
}

void CaOrchestrateWidget::load_remote(const std::string& platform) {
  const std::string name = platform == kDiscord ? "Discord" : "Telegram";
  send("GET", remote_status_path(platform), "", [this, platform, name](const CaReply& reply) {
    RemoteBox& box = remote_boxes_[platform];
    // Until a status read succeeds the state is unknown: Pair, Unbind and the bot toggle stay
    // off (the toggle cannot tell start from stop, unbind has no list to pick from).
    auto unknown = [this, &box, platform](const std::string& why, Tone tone) {
      box.pair->setEnabled(false);
      box.unbind->setEnabled(false);
      box.toggle->setEnabled(false);
      remotes_.erase(platform);
      box.table->setRowCount(0);
      box.token->setText(QStringLiteral("Bot token: unknown"));
      ov::set_label_tone(box.token, Tone::kMuted);
      box.runner->clear();
      set_note(box.note, why, tone);
    };
    if (!reply.ok()) {
      if (remotes_.count(platform)) {
        set_note(box.note, failure(reply, "The " + name + " remote"), failure_tone(reply));
        return;
      }
      unknown(failure(reply, "The " + name + " remote"), failure_tone(reply));
      return;
    }
    RemoteStatus status;
    if (!parse_remote_status(platform, reply.body, status)) {
      if (remotes_.count(platform)) {
        set_note(box.note, "The " + name + " remote: the reply is not a JSON object", Tone::kError);
        return;
      }
      unknown("The " + name + " remote: the reply is not a JSON object", Tone::kError);
      return;
    }
    remotes_[platform] = status;
    box.pair->setEnabled(true);
    box.unbind->setEnabled(!status.bound.empty());
    box.token->setText(!status.token_set ? QStringLiteral("Bot token: unknown")
                       : *status.token_set ? QStringLiteral("Bot token: set")
                                           : QStringLiteral("Bot token: missing"));
    ov::set_label_tone(box.token, status.token_set == true ? Tone::kOk : Tone::kWarn);
    std::string runner = runner_label(status);
    if (status.running == true && !status.started_at.empty()) {
      runner = "Bot running since " + ca_work::short_time(status.started_at);
    }
    box.runner->setText(qs(runner));
    ov::set_label_tone(box.runner, status.running == true ? Tone::kOk
                                   : status.error.empty() ? Tone::kMuted
                                                          : Tone::kError);
    box.toggle->setText(status.running == true ? QStringLiteral("Stop bot") : QStringLiteral("Start bot"));
    box.toggle->setEnabled(status.running.has_value());
    box.table->setRowCount(static_cast<int>(status.bound.size()));
    for (int i = 0; i < static_cast<int>(status.bound.size()); ++i) {
      const auto& u = status.bound[static_cast<size_t>(i)];
      box.table->setItem(i, 0, ov::num_cell(u.user_id));
      box.table->setItem(i, 1, ov::num_cell(u.target_id));
      box.table->setItem(i, 2, ov::cell(u.username.empty() ? "-" : u.username));
      box.table->setItem(i, 3, ov::cell(ca_work::short_time(u.bound_at)));
    }
    ov::fit_columns(box.table, 200);
    if (!status.pairing_code.empty()) {
      set_note(box.note, "Pairing code " + status.pairing_code + " open until " +
                             ca_work::short_time(status.pairing_expires_at) + ".",
               Tone::kMuted);
    } else {
      set_note(box.note, status.bound.empty() ? "No bound users." : "", Tone::kMuted);
    }
  });
}

void CaOrchestrateWidget::toggle_remote(const std::string& platform) {
  const auto it = remotes_.find(platform);
  if (it == remotes_.end() || !it->second.running) return;
  const bool stop = *it->second.running;
  RemoteBox& box = remote_boxes_[platform];
  box.toggle->setEnabled(false);
  // Discord's {interval_secs} is left to control's default (runner.MIN_POLL_SECS).
  send("POST", stop ? remote_stop_path(platform) : remote_start_path(platform), "{}",
       [this, platform](const CaReply& reply) {
         RemoteBox& b = remote_boxes_[platform];
         if (!reply.ok()) {
           b.toggle->setEnabled(true);
           set_note(b.note, failure(reply, "The bot"), failure_tone(reply));
           return;
         }
         load_remote(platform);
       });
}

void CaOrchestrateWidget::pair_remote(const std::string& platform) {
  RemoteBox& box = remote_boxes_[platform];
  const std::string channel = box.channel ? box.channel->text().trimmed().toStdString() : std::string();
  const auto body = remote_pair_body(platform, channel);
  if (!body) {
    set_note(box.note, "Give the Discord channel id to pair in (digits only).", Tone::kError);
    return;
  }
  send("POST", remote_pair_path(platform), *body, [this, platform, channel](const CaReply& reply) {
    RemoteBox& b = remote_boxes_[platform];
    if (!reply.ok()) {
      set_note(b.note, failure(reply, "Pairing"), failure_tone(reply));
      return;
    }
    const std::string code = parse_pairing_code(reply.body);
    set_note(b.note, code.empty() ? "Pairing started." : pairing_hint(platform, code, channel), Tone::kOk);
  });
}

void CaOrchestrateWidget::unbind_remote(const std::string& platform) {
  RemoteBox& box = remote_boxes_[platform];
  const auto rows = box.table->selectionModel()->selectedRows();
  const auto it = remotes_.find(platform);
  if (rows.isEmpty() || it == remotes_.end() || rows.front().row() >= static_cast<int>(it->second.bound.size())) {
    set_note(box.note, "Select the user to unbind.", Tone::kMuted);
    return;
  }
  const std::string user = it->second.bound[static_cast<size_t>(rows.front().row())].user_id;
  const auto body = remote_unbind_body(platform, user);
  if (!body) {
    set_note(box.note, "The selected user has no usable id (" + user + ").", Tone::kError);
    return;
  }
  send("POST", remote_unbind_path(platform), *body, [this, platform](const CaReply& reply) {
    if (!reply.ok()) {
      set_note(remote_boxes_[platform].note, failure(reply, "Unbind"), failure_tone(reply));
      return;
    }
    load_remote(platform);
  });
}

}  // namespace rp::dashboard::ca_orchestrate
