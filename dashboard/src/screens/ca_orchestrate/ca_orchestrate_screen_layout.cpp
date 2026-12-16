// Orchestrate: the widget layout, its Setup and Remote tabs and their cards.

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

QPushButton* button(QWidget* parent, const QString& text, const char* name) {
  auto* b = new QPushButton(text, parent);
  b->setObjectName(name);
  return b;
}

QLabel* note_label(QWidget* parent, const char* name) {
  auto* label = new QLabel(parent);
  label->setObjectName(name);
  label->setWordWrap(true);
  label->setTextInteractionFlags(Qt::TextSelectableByMouse);
  label->hide();
  return label;
}

QTableWidget* edit_table(QWidget* parent, const QStringList& headers, const char* name) {
  auto* table = new QTableWidget(0, headers.size(), parent);
  table->setObjectName(name);
  table->setHorizontalHeaderLabels(headers);
  table->horizontalHeader()->setStretchLastSection(true);
  table->verticalHeader()->setVisible(false);
  table->setSelectionBehavior(QAbstractItemView::SelectRows);
  table->setSelectionMode(QAbstractItemView::SingleSelection);
  return table;
}

}  // namespace

// ---------------------------------------------------------------------------- layout

void CaOrchestrateWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);

  auto* header = new QHBoxLayout();
  auto* title_col = new QVBoxLayout();
  title_col->addWidget(ov::card_title(this, QStringLiteral("Orchestrate")));
  title_col->addWidget(ov::muted_label(
      this, QStringLiteral("Configure the agent team, run tasks, start harnesses and manage remote access.")));
  header->addLayout(title_col, 1);
  task_btn_ = button(this, QStringLiteral("Task"), "caOrchestrateTaskButton");
  approvals_btn_ = button(this, QStringLiteral("Approvals"), "caOrchestrateApprovalsButton");
  os_tools_btn_ = button(this, QStringLiteral("Tool approvals"), "caOrchestrateOsToolsButton");
  auto* refresh_btn = button(this, QStringLiteral("Refresh"), "caOrchestrateRefresh");
  header->addWidget(task_btn_);
  header->addWidget(approvals_btn_);
  header->addWidget(os_tools_btn_);
  header->addWidget(refresh_btn);
  layout->addLayout(header);

  problem_ = note_label(this, "caOrchestrateProblem");
  layout->addWidget(problem_);

  tabs_ = new QTabWidget(this);
  tabs_->setObjectName(QStringLiteral("caOrchestrateTabs"));
  tabs_->addTab(build_setup_tab(), QStringLiteral("Setup && Config"));
  tabs_->addTab(build_remote_tab(), QStringLiteral("Remote"));
  layout->addWidget(tabs_, 1);

  connect(refresh_btn, &QPushButton::clicked, this, [this] { refresh(); });
  connect(task_btn_, &QPushButton::clicked, this, [this] { open_task_dialog(); });
  connect(approvals_btn_, &QPushButton::clicked, this, [this] { open_approval_dialog(); });
  connect(os_tools_btn_, &QPushButton::clicked, this, [this] { open_os_tool_dialog(); });
  connect(tabs_, &QTabWidget::currentChanged, this, [this](int) {
    if (active_) refresh();
  });

  task_dialog_ = new TaskDialog(this);
  task_dialog_->on_send_input = [this](const std::string& id, const std::string& text) { send_input(id, text); };
  task_dialog_->on_cancel = [this] { cancel_run(); };
  approval_dialog_ = new ApprovalDialog(this);
  approval_dialog_->on_answer = [this](const std::string& id, const std::string& text) { send_input(id, text); };
  approval_dialog_->on_resolve = [this](const std::string& id, bool approve) { resolve_wake(id, approve); };
  approval_dialog_->on_resolve_send = [this](const std::string& id, bool approve) {
    resolve_gated_send(id, approve);
  };
  approval_dialog_->on_refresh = [this] { load_gates(); };
  os_tool_dialog_ = new OsToolDialog(this);
  os_tool_dialog_->on_decide = [this](const std::string& id, bool approve) { decide_os_tool(id, approve); };
  update_run_view();
}

namespace {

QScrollArea* scroll_page(QWidget* parent, QWidget** content, QVBoxLayout** layout) {
  auto* scroll = new QScrollArea(parent);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  *content = new QWidget(scroll);
  *layout = new QVBoxLayout(*content);
  scroll->setWidget(*content);
  return scroll;
}

}  // namespace

QWidget* CaOrchestrateWidget::build_setup_tab() {
  QWidget* page = nullptr;
  QVBoxLayout* layout = nullptr;
  auto* scroll = scroll_page(this, &page, &layout);
  layout->addWidget(build_run_card(page));
  layout->addWidget(build_harness_card(page));
  layout->addWidget(build_llama_card(page));
  layout->addStretch(1);
  return scroll;
}

QWidget* CaOrchestrateWidget::build_remote_tab() {
  QWidget* page = nullptr;
  QVBoxLayout* layout = nullptr;
  auto* scroll = scroll_page(this, &page, &layout);
  layout->addWidget(build_listeners_card(page));
  layout->addWidget(build_endpoint_card(page));
  auto* remotes = new QHBoxLayout();
  remotes->addWidget(build_remote_card(page, kTelegram, QStringLiteral("Telegram remote")), 1);
  remotes->addWidget(build_remote_card(page, kDiscord, QStringLiteral("Discord remote")), 1);
  layout->addLayout(remotes);
  layout->addStretch(1);
  return scroll;
}

QWidget* CaOrchestrateWidget::build_run_card(QWidget* parent) {
  QVBoxLayout* col = nullptr;
  auto* card = ov::make_card(parent, QStringLiteral("Agent team configuration"), &col);

  auto* ws_row = new QHBoxLayout();
  ws_row->addWidget(ov::muted_label(card, QStringLiteral("Workspace root")));
  work_dir_ = new QLineEdit(card);
  work_dir_->setObjectName(QStringLiteral("caOrchestrateWorkDir"));
  work_dir_->setPlaceholderText(QStringLiteral("/absolute/path/to/workspace"));
  ws_row->addWidget(work_dir_, 1);
  auto* mcp_default = button(card, QStringLiteral("Default MCP config"), "caOrchestrateMcpDefault");
  ws_row->addWidget(mcp_default);
  col->addLayout(ws_row);

  col->addWidget(ov::muted_label(card, QStringLiteral("Roles run in order. Each needs a provider and a model; "
                                                      "an endpoint links an OpenAI-compatible service.")));
  roles_table_ = edit_table(card,
                            {QStringLiteral("Role"), QStringLiteral("Provider"), QStringLiteral("Model"),
                             QStringLiteral("Endpoint"), QStringLiteral("Link"), QStringLiteral("Prompt file")},
                            "caOrchestrateRoles");
  roles_table_->setMinimumHeight(150);
  col->addWidget(roles_table_);
  auto* role_buttons = new QHBoxLayout();
  auto* add_role = button(card, QStringLiteral("Add role"), "caOrchestrateAddRole");
  auto* remove_role = button(card, QStringLiteral("Remove role"), "caOrchestrateRemoveRole");
  role_buttons->addWidget(add_role);
  role_buttons->addWidget(remove_role);
  role_buttons->addStretch(1);
  col->addLayout(role_buttons);

  auto* grid = new QGridLayout();
  grid->addWidget(ov::muted_label(card, QStringLiteral("MCP config")), 0, 0);
  grid->addWidget(ov::muted_label(card, QStringLiteral("Task")), 0, 1);
  mcp_edit_ = new QPlainTextEdit(card);
  mcp_edit_->setObjectName(QStringLiteral("caOrchestrateMcp"));
  mcp_edit_->setMinimumHeight(110);
  mcp_edit_->setMaximumHeight(160);
  task_edit_ = new QPlainTextEdit(card);
  task_edit_->setObjectName(QStringLiteral("caOrchestrateTask"));
  task_edit_->setPlaceholderText(QStringLiteral("What should the team do?"));
  task_edit_->setMinimumHeight(110);
  task_edit_->setMaximumHeight(160);
  grid->addWidget(mcp_edit_, 1, 0);
  grid->addWidget(task_edit_, 1, 1);
  grid->setColumnStretch(0, 1);
  grid->setColumnStretch(1, 1);
  col->addLayout(grid);

  auto* run_row = new QHBoxLayout();
  run_pill_ = ca_work::make_pill(card);
  run_row->addWidget(run_pill_);
  run_note_ = new QLabel(card);
  run_note_->setObjectName(QStringLiteral("caOrchestrateRunNote"));
  run_note_->setWordWrap(true);
  run_note_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  run_row->addWidget(run_note_, 1);
  cancel_btn_ = button(card, QStringLiteral("Cancel"), "caOrchestrateCancel");
  run_btn_ = button(card, QStringLiteral("Run task"), "caOrchestrateRun");
  run_row->addWidget(cancel_btn_);
  run_row->addWidget(run_btn_);
  col->addLayout(run_row);

  // LayoutStore's file, not a bare QSettings: tests and demos point it at a temp INI.
  const auto settings = rp::dashboard::common::LayoutStore::make_settings();
  work_dir_->setText(settings->value(kWorkDirKey).toString());
  fill_roles(roles_from_json(settings->value(kRolesKey).toString().toStdString()));
  const QString mcp = settings->value(kMcpKey).toString();
  mcp_edit_->setPlainText(mcp.isEmpty() ? qs(default_mcp_config(work_dir_->text().toStdString())) : mcp);

  connect(mcp_default, &QPushButton::clicked, this, [this] {
    mcp_edit_->setPlainText(qs(default_mcp_config(work_dir_->text().trimmed().toStdString())));
  });
  connect(add_role, &QPushButton::clicked, this, [this] {
    RoleDraft role;
    role.name = "New Role " + std::to_string(roles_table_->rowCount() + 1);
    role.provider = "openai";
    role.model = "gpt-4o-mini";
    add_role_row(role);
  });
  connect(remove_role, &QPushButton::clicked, this, [this] {
    const auto rows = roles_table_->selectionModel()->selectedRows();
    if (!rows.isEmpty()) roles_table_->removeRow(rows.front().row());
  });
  connect(work_dir_, &QLineEdit::editingFinished, this, [this] {
    save_form();
    load_sessions();
  });
  server_path::add_server_browse(work_dir_, transport_, server_path::Pick::Folder, [this] {
    save_form();
    load_sessions();
  });
  connect(run_btn_, &QPushButton::clicked, this, [this] { run_task(); });
  connect(cancel_btn_, &QPushButton::clicked, this, [this] { cancel_run(); });
  return card;
}

QWidget* CaOrchestrateWidget::build_harness_card(QWidget* parent) {
  QVBoxLayout* col = nullptr;
  auto* card = ov::make_card(parent, QStringLiteral("Harness interfaces"), &col);
  col->addWidget(ov::muted_label(
      card, QStringLiteral("Managed sessions control starts in the workspace root above. Claude, Cursor, Gemini, "
                           "Qwen and Kimi start a new session; the others need their real session id.")));
  auto* row = new QHBoxLayout();
  harness_box_ = new QComboBox(card);
  harness_box_->setObjectName(QStringLiteral("caOrchestrateHarness"));
  for (const std::string& h : managed_harnesses()) harness_box_->addItem(qs(h));
  harness_box_->setCurrentText(QStringLiteral("claude"));
  row->addWidget(harness_box_);
  disk_id_ = new QLineEdit(card);
  disk_id_->setObjectName(QStringLiteral("caOrchestrateDiskId"));
  disk_id_->setPlaceholderText(QStringLiteral("Disk session id (blank: new session)"));
  row->addWidget(disk_id_, 1);
  harness_start_ = button(card, QStringLiteral("Start managed"), "caOrchestrateHarnessStart");
  harness_stop_ = button(card, QStringLiteral("Stop managed"), "caOrchestrateHarnessStop");
  row->addWidget(harness_start_);
  row->addWidget(harness_stop_);
  col->addLayout(row);
  harness_note_ = note_label(card, "caOrchestrateHarnessNote");
  col->addWidget(harness_note_);
  sessions_table_ = ov::make_table(card,
                                   {QStringLiteral("Harness"), QStringLiteral("Mode"), QStringLiteral("State"),
                                    QStringLiteral("PID"), QStringLiteral("Registered"),
                                    QStringLiteral("Disk session")},
                                   "caOrchestrateSessions");
  sessions_table_->setMinimumHeight(120);
  col->addWidget(sessions_table_);
  connect(harness_start_, &QPushButton::clicked, this, [this] { start_harness(); });
  connect(harness_stop_, &QPushButton::clicked, this, [this] { stop_harness(); });
  return card;
}

QWidget* CaOrchestrateWidget::build_llama_card(QWidget* parent) {
  QVBoxLayout* col = nullptr;
  auto* card = ov::make_card(parent, QStringLiteral("llama.cpp server"), &col);
  col->addWidget(ov::muted_label(
      card, QStringLiteral("Runs llama-server as a job of CA control on 127.0.0.1; it keeps running after "
                           "the dashboard closes.")));
  auto* row = new QHBoxLayout();
  row->addWidget(ov::muted_label(card, QStringLiteral("Model file")));
  llama_model_ = new QLineEdit(card);
  llama_model_->setObjectName(QStringLiteral("caOrchestrateLlamaModel"));
  llama_model_->setPlaceholderText(QStringLiteral("Absolute path to the model file"));
  server_path::add_server_browse(llama_model_, transport_, server_path::Pick::File);
  row->addWidget(llama_model_, 1);
  row->addWidget(ov::muted_label(card, QStringLiteral("Port")));
  llama_port_ = new QLineEdit(QStringLiteral("8080"), card);
  llama_port_->setObjectName(QStringLiteral("caOrchestrateLlamaPort"));
  llama_port_->setMaximumWidth(90);
  row->addWidget(llama_port_);
  llama_launch_ = button(card, QStringLiteral("Launch"), "caOrchestrateLlamaLaunch");
  llama_stop_ = button(card, QStringLiteral("Stop selected"), "caOrchestrateLlamaStop");
  row->addWidget(llama_launch_);
  row->addWidget(llama_stop_);
  col->addLayout(row);
  llama_note_ = note_label(card, "caOrchestrateLlamaNote");
  col->addWidget(llama_note_);
  llama_table_ = ov::make_table(card,
                                {QStringLiteral("Session"), QStringLiteral("Base URL"), QStringLiteral("PID"),
                                 QStringLiteral("State"), QStringLiteral("Exit")},
                                "caOrchestrateLlamaJobs");
  llama_table_->setMinimumHeight(90);
  col->addWidget(llama_table_);
  llama_log_ = new QPlainTextEdit(card);
  llama_log_->setObjectName(QStringLiteral("caOrchestrateLlamaLog"));
  llama_log_->setReadOnly(true);
  llama_log_->setMaximumHeight(90);
  llama_log_->setPlaceholderText(QStringLiteral("Select a job to see the end of its log."));
  col->addWidget(llama_log_);
  connect(llama_launch_, &QPushButton::clicked, this, [this] { launch_llama(); });
  connect(llama_stop_, &QPushButton::clicked, this, [this] { stop_llama(); });
  connect(llama_table_, &QTableWidget::itemSelectionChanged, this, [this] {
    const auto rows = llama_table_->selectionModel()->selectedRows();
    const int row = rows.isEmpty() ? -1 : rows.front().row();
    llama_log_->setPlainText(row >= 0 && row < static_cast<int>(jobs_.size())
                                 ? qs(log_tail(jobs_[static_cast<size_t>(row)].log, 12))
                                 : QString());
  });
  return card;
}

QWidget* CaOrchestrateWidget::build_listeners_card(QWidget* parent) {
  QVBoxLayout* col = nullptr;
  auto* card = ov::make_card(parent, QStringLiteral("Remote control bridge"), &col);
  auto* tcp_row = new QHBoxLayout();
  tcp_row->addWidget(ov::muted_label(card, QStringLiteral("TCP server (port 5555)")));
  tcp_pill_ = ca_work::make_pill(card);
  tcp_row->addWidget(tcp_pill_);
  tcp_status_ = new QLabel(QString::fromLatin1(kListenerUnknown), card);
  tcp_status_->setObjectName(QStringLiteral("caOrchestrateTcpStatus"));
  tcp_row->addWidget(tcp_status_, 1);
  server_ip_ = new QLabel(card);
  server_ip_->setObjectName(QStringLiteral("caOrchestrateServerIp"));
  server_ip_->setTextInteractionFlags(Qt::TextSelectableByMouse);
  tcp_row->addWidget(server_ip_);
  tcp_btn_ = button(card, QStringLiteral("Start server"), "caOrchestrateTcpToggle");
  tcp_row->addWidget(tcp_btn_);
  col->addLayout(tcp_row);
  col->addWidget(ov::muted_label(
      card, QStringLiteral("Control from the Android app over Wi-Fi. Pairing needs the LAN TCP auth token from "
                           "Settings (tool.tcp.auth_token or CA_TCP_AUTH_TOKEN). Unauthenticated clients are "
                           "rejected.")));

  auto* a2a_row = new QHBoxLayout();
  a2a_row->addWidget(ov::muted_label(card, QStringLiteral("A2A listener")));
  a2a_pill_ = ca_work::make_pill(card);
  a2a_row->addWidget(a2a_pill_);
  a2a_status_ = new QLabel(QString::fromLatin1(kListenerUnknown), card);
  a2a_status_->setObjectName(QStringLiteral("caOrchestrateA2aStatus"));
  a2a_row->addWidget(a2a_status_, 1);
  a2a_bind_ = new QLineEdit(card);
  a2a_bind_->setObjectName(QStringLiteral("caOrchestrateA2aBind"));
  a2a_bind_->setPlaceholderText(QStringLiteral("Bind address"));
  a2a_bind_->setMaximumWidth(180);
  a2a_row->addWidget(a2a_bind_);
  a2a_port_ = new QLineEdit(card);
  a2a_port_->setObjectName(QStringLiteral("caOrchestrateA2aPort"));
  a2a_port_->setPlaceholderText(QStringLiteral("Port"));
  a2a_port_->setMaximumWidth(80);
  a2a_row->addWidget(a2a_port_);
  a2a_btn_ = button(card, QStringLiteral("Start A2A"), "caOrchestrateA2aToggle");
  a2a_row->addWidget(a2a_btn_);
  col->addLayout(a2a_row);
  col->addWidget(ov::muted_label(
      card, QStringLiteral("A2A starts only when orchestration.a2a_enabled is on in Settings.")));
  listeners_note_ = note_label(card, "caOrchestrateListenersNote");
  col->addWidget(listeners_note_);
  connect(tcp_btn_, &QPushButton::clicked, this, [this] { toggle_tcp(); });
  connect(a2a_btn_, &QPushButton::clicked, this, [this] { toggle_a2a(); });
  ca_work::set_pill(tcp_pill_, QStringLiteral("Unknown"), QStringLiteral("muted"));
  ca_work::set_pill(a2a_pill_, QStringLiteral("Unknown"), QStringLiteral("muted"));
  return card;
}

QWidget* CaOrchestrateWidget::build_endpoint_card(QWidget* parent) {
  QVBoxLayout* col = nullptr;
  auto* card = ov::make_card(parent, QStringLiteral("OpenAI-compatible endpoint"), &col);
  col->addWidget(ov::muted_label(
      card, QStringLiteral("Connect means roles send chat completions to this address; Check asks the "
                           "address followed by /models. Neither starts or stops a server.")));
  auto* row = new QHBoxLayout();
  endpoint_edit_ = new QLineEdit(card);
  endpoint_edit_->setObjectName(QStringLiteral("caOrchestrateEndpoint"));
  endpoint_edit_->setPlaceholderText(QStringLiteral("http://127.0.0.1:8080/v1"));
  row->addWidget(endpoint_edit_, 1);
  endpoint_pill_ = ca_work::make_pill(card);
  row->addWidget(endpoint_pill_);
  endpoint_connect_ = button(card, QStringLiteral("Connect"), "caOrchestrateEndpointConnect");
  endpoint_disconnect_ = button(card, QStringLiteral("Disconnect"), "caOrchestrateEndpointDisconnect");
  endpoint_check_ = button(card, QStringLiteral("Check"), "caOrchestrateEndpointCheck");
  row->addWidget(endpoint_connect_);
  row->addWidget(endpoint_disconnect_);
  row->addWidget(endpoint_check_);
  col->addLayout(row);
  auto* key_row = new QHBoxLayout();
  key_row->addWidget(ov::muted_label(card, QStringLiteral("API key")));
  api_key_ = new QLineEdit(card);
  api_key_->setObjectName(QStringLiteral("caOrchestrateApiKey"));
  api_key_->setEchoMode(QLineEdit::Password);
  api_key_->setPlaceholderText(QStringLiteral("Stored in the keyring; never shown again"));
  key_row->addWidget(api_key_, 1);
  key_save_ = button(card, QStringLiteral("Save key"), "caOrchestrateKeySave");
  key_clear_ = button(card, QStringLiteral("Clear key"), "caOrchestrateKeyClear");
  key_row->addWidget(key_save_);
  key_row->addWidget(key_clear_);
  key_status_ = new QLabel(card);
  key_status_->setObjectName(QStringLiteral("caOrchestrateKeyStatus"));
  key_row->addWidget(key_status_);
  col->addLayout(key_row);
  endpoint_note_ = note_label(card, "caOrchestrateEndpointNote");
  col->addWidget(endpoint_note_);
  ca_work::set_pill(endpoint_pill_, QStringLiteral("Not linked"), QStringLiteral("muted"));
  set_endpoint_link_available(false);
  connect(endpoint_connect_, &QPushButton::clicked, this, [this] { endpoint_link(true); });
  connect(endpoint_disconnect_, &QPushButton::clicked, this, [this] { endpoint_link(false); });
  connect(endpoint_check_, &QPushButton::clicked, this, [this] { check_endpoint(); });
  connect(endpoint_edit_, &QLineEdit::editingFinished, this, [this] { load_key_status(); });
  connect(key_save_, &QPushButton::clicked, this, [this] { save_key(false); });
  connect(key_clear_, &QPushButton::clicked, this, [this] { save_key(true); });
  return card;
}

QWidget* CaOrchestrateWidget::build_remote_card(QWidget* parent, const std::string& platform,
                                                const QString& title) {
  QVBoxLayout* col = nullptr;
  auto* card = ov::make_card(parent, title, &col);
  RemoteBox box;
  auto* head = new QHBoxLayout();
  box.token = new QLabel(card);
  box.token->setObjectName(QStringLiteral("caOrchestrateRemoteToken"));
  head->addWidget(box.token);
  box.runner = new QLabel(card);
  box.runner->setObjectName(QStringLiteral("caOrchestrateRemoteRunner"));
  box.runner->setWordWrap(true);
  head->addWidget(box.runner, 1);
  box.toggle = button(card, QStringLiteral("Start bot"), "caOrchestrateRemoteToggle");
  box.toggle->setEnabled(false);
  head->addWidget(box.toggle);
  col->addLayout(head);
  box.table = ov::make_table(card,
                             {QStringLiteral("User"),
                              platform == kDiscord ? QStringLiteral("Channel") : QStringLiteral("Chat"),
                              QStringLiteral("Username"), QStringLiteral("Bound")},
                             platform == kDiscord ? "caOrchestrateDiscordBound" : "caOrchestrateTelegramBound");
  box.table->setMinimumHeight(90);
  col->addWidget(box.table);
  auto* row = new QHBoxLayout();
  if (platform == kDiscord) {
    box.channel = new QLineEdit(card);
    box.channel->setObjectName(QStringLiteral("caOrchestrateDiscordChannel"));
    box.channel->setPlaceholderText(QStringLiteral("Channel id"));
    row->addWidget(box.channel, 1);
  } else {
    row->addStretch(1);
  }
  box.pair = button(card, QStringLiteral("Pair"), "caOrchestrateRemotePair");
  box.unbind = button(card, QStringLiteral("Unbind selected"), "caOrchestrateRemoteUnbind");
  box.pair->setEnabled(false);
  box.unbind->setEnabled(false);
  row->addWidget(box.pair);
  row->addWidget(box.unbind);
  col->addLayout(row);
  box.note = note_label(card, "caOrchestrateRemoteNote");
  col->addWidget(box.note);
  col->addWidget(ov::muted_label(
      card, QStringLiteral("The bot runs inside CA control (`ca %1 run`); tokens are in Settings -> Credentials.")
                .arg(qs(platform))));
  connect(box.toggle, &QPushButton::clicked, this, [this, platform] { toggle_remote(platform); });
  connect(box.pair, &QPushButton::clicked, this, [this, platform] { pair_remote(platform); });
  connect(box.unbind, &QPushButton::clicked, this, [this, platform] { unbind_remote(platform); });
  remote_boxes_[platform] = box;
  return card;
}

}  // namespace rp::dashboard::ca_orchestrate
