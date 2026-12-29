// Orchestrate: the agent team and task form, harness interfaces, llama.cpp jobs, the Remote
// tab and the approval dialogs (React Orchestrate -> Setup & Config, RemotePanel, TaskTab,
// ApprovalPanel, OsToolApprovalModal).

#include "screens/ca_orchestrate/ca_orchestrate_screen.hpp"

#include <QDateTime>
#include <QFrame>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QScrollArea>
#include <QVBoxLayout>

#include <algorithm>
#include <memory>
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

constexpr int kOsToolPollMs = 4000;  // OsToolApprovalModal DEFAULT_POLL_MS

std::string role_json(const RoleDraft& role) { return roles_to_json({role}); }

RoleDraft role_from_item(const QTableWidgetItem* item) {
  if (!item) return {};
  const auto roles = roles_from_json(item->data(Qt::UserRole).toString().toStdString());
  return roles.empty() ? RoleDraft{} : roles.front();
}

}  // namespace

// ---------------------------------------------------------------------------- lifetime

CaOrchestrateWidget::CaOrchestrateWidget(QWidget* parent, CaTransport* transport, CaTransport* long_transport)
    : QWidget(parent) {
  if (transport) {
    transport_ = transport;
    long_transport_ = long_transport ? long_transport : transport;
  } else {
    own_transport_ = std::make_unique<ov::ApiTransport>(this);
    own_long_transport_ = std::make_unique<ov::ApiTransport>(this);
    // POST /ca/run is held until the task ends; an approved OS tool call is answered only after
    // its command ran (up to os_tool's 30 s timeout). 0 keeps that hold unbounded.
    own_long_transport_->set_timeout_ms(0);
    transport_ = own_transport_.get();
    long_transport_ = own_long_transport_.get();
  }
  now_ms_ = [] { return static_cast<int64_t>(QDateTime::currentMSecsSinceEpoch()); };
  poll_timer_ = new QTimer(this);
  poll_timer_->setSingleShot(true);
  connect(poll_timer_, &QTimer::timeout, this, [this] { poll_events_now(); });
  os_tool_timer_ = new QTimer(this);
  os_tool_timer_->setInterval(kOsToolPollMs);
  connect(os_tool_timer_, &QTimer::timeout, this, [this] { poll_os_tools(); });
  build_ui();
}

CaOrchestrateWidget::~CaOrchestrateWidget() {
  // ~QWidget closes a still-visible window after the members are gone, and the focus moving
  // out of a child then emits signals (editingFinished on the workspace and endpoint fields)
  // into handlers that use them. Cut every child's connections to this widget first.
  for (QObject* child : findChildren<QObject*>()) disconnect(child, nullptr, this, nullptr);
}

void CaOrchestrateWidget::set_api(rp::dashboard::ApiClient* api) {
  if (own_transport_) own_transport_->use(api);
  if (own_long_transport_) own_long_transport_->use(api);
}

void CaOrchestrateWidget::send(const std::string& verb, const std::string& path, const std::string& body,
                               ov::CaReplyFn done) {
  transport_->send(verb, path, body, std::move(done));
}

void CaOrchestrateWidget::send_long(const std::string& verb, const std::string& path, const std::string& body,
                                    ov::CaReplyFn done) {
  long_transport_->send(verb, path, body, std::move(done));
}

void CaOrchestrateWidget::activate() {
  active_ = true;
  if (!models_loaded_) load_models();
  refresh();
  schedule_poll(0);
  os_tool_timer_->start();
  poll_os_tools();
}

void CaOrchestrateWidget::deactivate() {
  active_ = false;
  os_tool_timer_->stop();
  if (!run_.live()) {
    poll_timer_->stop();
    ++event_generation_;  // a read still out does not re-arm
    polling_ = false;
  }
}

void CaOrchestrateWidget::refresh() {
  shown_revision_ = -1;  // repaint the run note in the current theme
  update_run_view();
  if (tabs_->currentIndex() == 1) {
    refresh_remote();
  } else {
    refresh_setup();
  }
}

void CaOrchestrateWidget::refresh_setup() {
  load_sessions();
  load_llama_jobs();
}

void CaOrchestrateWidget::refresh_remote() {
  load_listeners();
  probe_endpoint_link();
  load_key_status();
  load_remote(kTelegram);
  load_remote(kDiscord);
}

void CaOrchestrateWidget::select_tab(const std::string& id) {
  tabs_->setCurrentIndex(id == "remote" ? 1 : 0);
}

void CaOrchestrateWidget::show_problem(const std::string& text) {
  problem_->setText(qs(text));
  ov::set_label_tone(problem_, Tone::kError);
  problem_->setVisible(!text.empty());
}

void CaOrchestrateWidget::set_note(QLabel* label, const std::string& text, Tone tone) {
  label->setText(qs(text));
  ov::set_label_tone(label, tone);
  label->setVisible(!text.empty());
}

// ---------------------------------------------------------------------------- roles

void CaOrchestrateWidget::fill_roles(const std::vector<RoleDraft>& roles) {
  roles_table_->setRowCount(0);
  for (const RoleDraft& role : roles) add_role_row(role);
}

void CaOrchestrateWidget::fill_model_box(QComboBox* box, const std::string& provider, const std::string& model) {
  box->clear();
  const auto it = models_.find(provider);
  if (it != models_.end()) {
    for (const std::string& m : it->second) box->addItem(qs(m));
  }
  if (!model.empty() && box->findText(qs(model)) < 0) box->insertItem(0, qs(model));
  box->setCurrentText(qs(model));
}

void CaOrchestrateWidget::add_role_row(const RoleDraft& role) {
  const int row = roles_table_->rowCount();
  roles_table_->insertRow(row);
  auto* name = new QTableWidgetItem(qs(role.name));
  name->setData(Qt::UserRole, qs(role_json(role)));
  roles_table_->setItem(row, 0, name);

  auto* provider = new QComboBox(roles_table_);
  provider->setObjectName(QStringLiteral("caOrchestrateRoleProvider"));
  for (const auto& [id, label] : providers()) provider->addItem(qs(label), qs(id));
  if (provider->findData(qs(role.provider)) < 0) provider->addItem(qs(role.provider), qs(role.provider));
  provider->setCurrentIndex(provider->findData(qs(role.provider)));
  roles_table_->setCellWidget(row, 1, provider);

  auto* model = new QComboBox(roles_table_);
  model->setObjectName(QStringLiteral("caOrchestrateRoleModel"));
  model->setEditable(true);
  fill_model_box(model, role.provider, role.model);
  roles_table_->setCellWidget(row, 2, model);
  connect(provider, &QComboBox::currentIndexChanged, model, [this, provider, model](int) {
    const std::string id = provider->currentData().toString().toStdString();
    const auto it = models_.find(id);
    // ConfigPanel handleProviderChange: the first model of the new provider.
    fill_model_box(model, id, it != models_.end() && !it->second.empty() ? it->second.front() : "");
  });

  roles_table_->setItem(row, 3, new QTableWidgetItem(qs(role.endpoint)));
  auto* link = new QComboBox(roles_table_);
  link->setObjectName(QStringLiteral("caOrchestrateRoleLink"));
  link->addItem(QStringLiteral("Connected"), QStringLiteral("connected"));
  link->addItem(QStringLiteral("Disconnected"), QStringLiteral("disconnected"));
  link->setCurrentIndex(role.endpoint_state == "disconnected" ? 1 : 0);
  roles_table_->setCellWidget(row, 4, link);
  roles_table_->setItem(row, 5, new QTableWidgetItem(qs(role.prompt_file)));
  roles_table_->resizeColumnsToContents();
  if (roles_table_->columnWidth(0) < 140) roles_table_->setColumnWidth(0, 140);
  if (roles_table_->columnWidth(2) < 180) roles_table_->setColumnWidth(2, 180);
  if (roles_table_->columnWidth(3) < 200) roles_table_->setColumnWidth(3, 200);
}

std::vector<RoleDraft> CaOrchestrateWidget::read_roles() const {
  std::vector<RoleDraft> out;
  for (int row = 0; row < roles_table_->rowCount(); ++row) {
    RoleDraft role = role_from_item(roles_table_->item(row, 0));
    if (const auto* name = roles_table_->item(row, 0)) role.name = name->text().trimmed().toStdString();
    if (auto* p = qobject_cast<QComboBox*>(roles_table_->cellWidget(row, 1))) {
      role.provider = p->currentData().toString().toStdString();
    }
    if (auto* m = qobject_cast<QComboBox*>(roles_table_->cellWidget(row, 2))) {
      role.model = m->currentText().trimmed().toStdString();
    }
    if (const auto* e = roles_table_->item(row, 3)) role.endpoint = e->text().trimmed().toStdString();
    if (auto* l = qobject_cast<QComboBox*>(roles_table_->cellWidget(row, 4))) {
      role.endpoint_state = l->currentData().toString().toStdString();
    }
    if (const auto* f = roles_table_->item(row, 5)) role.prompt_file = f->text().trimmed().toStdString();
    out.push_back(std::move(role));
  }
  return out;
}

void CaOrchestrateWidget::save_form() {
  const auto settings = rp::dashboard::common::LayoutStore::make_settings();
  const std::vector<RoleDraft> roles = read_roles();
  settings->setValue(kWorkDirKey, work_dir_->text().trimmed());
  settings->setValue(kRolesKey, qs(roles_to_json(roles)));
  settings->setValue(kMcpKey, mcp_edit_->toPlainText());
  settings->sync();
  sync_roles(roles);
}

void CaOrchestrateWidget::sync_roles(const std::vector<RoleDraft>& roles) {
  // savePersistedRoles: each role is upserted in the hub and its provider made the role's
  // default. React ignored failures; this sends only what changed since the last successful
  // sync. synced_roles_ is written only after every POST of this batch succeeds.
  const std::string key = roles_to_json(roles);
  if (key == synced_roles_) return;
  const int generation = ++roles_sync_generation_;
  int pending = 0;
  for (const RoleDraft& role : roles) pending += role.provider.empty() ? 1 : 2;
  if (pending == 0) {
    synced_roles_ = key;
    return;
  }
  auto left = std::make_shared<int>(pending);
  auto failed = std::make_shared<bool>(false);
  auto done = [this, generation, key, left, failed](bool ok) {
    if (!ok) *failed = true;
    if (--*left > 0) return;
    if (generation != roles_sync_generation_) return;
    if (!*failed) synced_roles_ = key;
  };
  for (const RoleDraft& role : roles) {
    send("POST", kRolesPath, role_upsert_body(role), [this, done](const CaReply& reply) {
      if (!reply.ok()) run_note_->setToolTip(qs(failure(reply, "Saving the role")));
      done(reply.ok());
    });
    if (!role.provider.empty()) {
      send("POST", kRoleProviderDefaultsPath, role_provider_default_body(role),
           [this, done](const CaReply& reply) {
             if (!reply.ok()) run_note_->setToolTip(qs(failure(reply, "Saving the role's provider")));
             done(reply.ok());
           });
    }
  }
}

void CaOrchestrateWidget::load_models() {
  send("GET", "/ca/models", "", [this](const CaReply& reply) {
    if (!reply.ok()) {
      run_note_->setToolTip(qs(failure(reply, "The model list")));
      return;
    }
    models_loaded_ = true;
    models_ = parse_models(reply.body);
    for (int row = 0; row < roles_table_->rowCount(); ++row) {
      auto* p = qobject_cast<QComboBox*>(roles_table_->cellWidget(row, 1));
      auto* m = qobject_cast<QComboBox*>(roles_table_->cellWidget(row, 2));
      if (p && m) fill_model_box(m, p->currentData().toString().toStdString(), m->currentText().toStdString());
    }
  });
}

// ---------------------------------------------------------------------------- Screen

CaOrchestrateScreen::CaOrchestrateScreen(QWidget* parent, CaTransport* transport, CaTransport* long_transport) {
  widget_ = new CaOrchestrateWidget(parent, transport, long_transport);
}

rp::dashboard::ScreenDescriptor CaOrchestrateScreen::descriptor() const {
  return {kScreenId, "Orchestrate", "Agents",
          "Agent team and task runs, harnesses, llama.cpp, remote listeners and approvals"};
}

void CaOrchestrateScreen::attach(const rp::dashboard::ScreenContext& ctx) { widget_->set_api(ctx.api); }

void CaOrchestrateScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  const auto tab = request.params.find("tab");
  if (tab != request.params.end()) widget_->select_tab(tab->second);
  widget_->activate();
  const auto dialog = request.params.find("dialog");
  if (dialog == request.params.end()) return;
  if (dialog->second == "task") widget_->open_task_dialog();
  if (dialog->second == "approvals") widget_->open_approval_dialog();
  if (dialog->second == "os-tools") widget_->open_os_tool_dialog();
}

void CaOrchestrateScreen::on_deactivated() { widget_->deactivate(); }

std::vector<rp::dashboard::ScreenCommand> CaOrchestrateScreen::commands() {
  return {
      {"ca-orchestrate.refresh", "Refresh Orchestrate", "Agents", "", "orchestrate refresh ca",
       [w = widget_]() { w->refresh(); }},
      {"ca-orchestrate.run", "Run the task", "Agents", "", "orchestrate run task agents ca",
       [w = widget_]() { w->run_task(); }},
      {"ca-orchestrate.approvals", "Open approvals", "Agents", "", "approvals gates ask agent ca",
       [w = widget_]() { w->open_approval_dialog(); }},
      {"ca-orchestrate.os-tools", "Open tool approvals", "Agents", "", "os tool approval ca",
       [w = widget_]() { w->open_os_tool_dialog(); }},
      {"ca-orchestrate.remote", "Show remote listeners", "Agents", "", "remote tcp a2a telegram discord ca",
       [w = widget_]() { w->select_tab("remote"); }},
  };
}

}  // namespace rp::dashboard::ca_orchestrate
