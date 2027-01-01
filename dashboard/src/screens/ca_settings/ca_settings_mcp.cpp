// ca-settings Creative Tools and External MCP tabs (CreativeToolsTab.tsx, ExternalMcpTab.tsx)
// over /ca/mcp/creative and /ca/mcp/external. Both are per workspace: without one the tab says
// so and sends nothing. The status parsers are ca-ops' (ca_ops_core.hpp).

#include <QClipboard>
#include <QGuiApplication>
#include <QTimer>

#include "screens/ca_overview/ca_tone.hpp"
#include "screens/ca_settings/ca_settings_tabs.hpp"
#include "screens/ca_settings/ca_settings_widgets.hpp"

namespace rp::dashboard::ca_settings {

using ca_overview_ops::cell;
using ca_overview_ops::fit_columns;
using ca_overview_ops::make_table;
using ca_overview_ops::set_item_tone;
using ca_overview_ops::set_label_tone;

namespace {

constexpr int kEnabledColumn = 4;

QTableWidgetItem* enabled_item(bool enabled) {
  auto* item = new QTableWidgetItem(enabled ? QStringLiteral("enabled") : QStringLiteral("off"));
  item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
  item->setCheckState(enabled ? Qt::Checked : Qt::Unchecked);
  item->setToolTip(QStringLiteral("Tick to write this server into the workspace's MCP configs."));
  return item;
}

}  // namespace

McpTab::McpTab(const std::string& family, CaTransport* transport, QWidget* parent)
    : SettingsTabBase(transport, parent), family_(family) {
  QWidget* pw = page_widget();
  const bool creative = family_ == "creative";
  QVBoxLayout* card = nullptr;
  page()->addWidget(make_card(pw, creative ? QStringLiteral("Creative tools MCP bridges")
                                           : QStringLiteral("External MCP servers"),
                              &card));
  workspace_label_ = muted_label(pw, QString());
  workspace_label_->setObjectName("caSettingsMcpWorkspace");
  card->addWidget(workspace_label_);

  auto* actions = new QHBoxLayout();
  actions->addStretch(1);
  reapply_ = new QPushButton(QStringLiteral("Re-apply to configs"), pw);
  reapply_->setObjectName("caSettingsMcpReapply");
  connect(reapply_, &QPushButton::clicked, this, [this] { reapply(); });
  actions->addWidget(reapply_);
  if (creative) {
    snippet_btn_ = new QPushButton(QStringLiteral("Copy Codex snippet"), pw);
    snippet_btn_->setObjectName("caSettingsCodexSnippet");
    connect(snippet_btn_, &QPushButton::clicked, this, [this] { copy_codex_snippet(); });
    actions->addWidget(snippet_btn_);
  }
  card->addLayout(actions);

  written_ = new QLabel(pw);
  written_->setObjectName("caSettingsMcpWritten");
  written_->setWordWrap(true);
  written_->hide();
  card->addWidget(written_);

  table_ = creative
               ? make_table(pw, {QStringLiteral("Tool"), QStringLiteral("Transport"), QStringLiteral("Bridge"),
                                 QStringLiteral("App"), QStringLiteral("Enabled"), QStringLiteral("Gated flag"),
                                 QStringLiteral("Bridge binary")},
                            "caSettingsCreativeTable")
               : make_table(pw, {QStringLiteral("Server"), QStringLiteral("Launcher"), QStringLiteral("Auth"),
                                 QStringLiteral("Sign-in hint"), QStringLiteral("Enabled"), QStringLiteral("Docs")},
                            "caSettingsExternalTable");
  table_->setTextElideMode(Qt::ElideMiddle);
  connect(table_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
    if (filling_ || item->column() != kEnabledColumn) return;
    // Later: the reply refills the table, and this item must outlive its own signal.
    const int row = item->row();
    const bool checked = item->checkState() == Qt::Checked;
    QTimer::singleShot(0, this, [this, row, checked] { set_enabled(row, checked); });
  });
  card->addWidget(table_);
  card->addWidget(muted_label(pw, creative
      ? QStringLiteral("Script execution in a bridge needs its gated flag, which is off by default for safety. "
                       "Enabling writes the bridge into the workspace's Claude, Gemini and opencode MCP configs.")
      : QStringLiteral("The registry never writes secrets into workspace files; the auth column is an advisory "
                       "hint from the app's environment.")));
  if (creative) {
    snippet_ = new QPlainTextEdit(pw);
    snippet_->setObjectName("caSettingsCodexSnippetView");
    snippet_->setReadOnly(true);
    snippet_->setPlaceholderText(QStringLiteral("The Codex TOML snippet appears here after Copy Codex snippet."));
    snippet_->setMaximumHeight(140);
    snippet_->hide();  // no empty pane until there is a snippet
    card->addWidget(snippet_);
  }
  page()->addStretch(1);
}

void McpTab::refresh() {
  ++generation_;
  set_notice({});
  written_->hide();
  const bool have = !scope_.root.empty();
  reapply_->setEnabled(have);
  if (snippet_btn_) snippet_btn_->setEnabled(have);
  table_->setVisible(have);
  if (!have) {
    workspace_label_->setText(family_ == "creative"
                                  ? QStringLiteral("Choose a workspace at the top to configure its creative tools "
                                                   "MCP bridges.")
                                  : QStringLiteral("Choose a workspace at the top to configure its external MCP "
                                                   "servers."));
    return;
  }
  workspace_label_->setText(
      family_ == "creative"
          ? QStringLiteral("Expose local creative software (Blender, Krita, Godot, Aseprite, Unreal, Unity, "
                           "OpenToonz, Ableton Live, CLIP STUDIO PAINT) and the Inkscape, FFmpeg, Colab "
                           "and ComfyUI helpers to coding agents in %1.")
                .arg(qs(shorten_path(scope_.root, 48)))
          : QStringLiteral("Shared external MCP servers (Perplexity and others) for coding agents in %1.")
                .arg(qs(shorten_path(scope_.root, 48))));
  const std::string path = family_ == "creative" ? ca_overview_ops::creative_tools_path(scope_.root)
                                                 : ca_overview_ops::external_mcp_path(scope_.root);
  load(path, family_ == "creative" ? "Creative tools" : "External MCP servers",
       [this](const std::string& body) { show_status(body, false); });
}

void McpTab::show_status(const std::string& body, bool reapply_notice) {
  std::vector<std::string> written;
  if (family_ == "creative") {
    ca_overview_ops::CreativeToolsStatus status;
    if (!ca_overview_ops::parse_creative_tools(body, status)) {
      set_notice("Creative tools: control sent a reply this screen cannot read.", Tone::kError);
      return;
    }
    show_creative(status);
    written = status.written_configs;
  } else {
    ca_overview_ops::ExternalMcpStatus status;
    if (!ca_overview_ops::parse_external_mcp(body, status)) {
      set_notice("External MCP servers: control sent a reply this screen cannot read.", Tone::kError);
      return;
    }
    show_external(status);
    written = status.written_configs;
  }
  const std::string notice = written_configs_notice(written, reapply_notice);
  written_->setText(qs(notice));
  written_->setVisible(!notice.empty());
  set_label_tone(written_, Tone::kOk);
}

void McpTab::show_creative(const ca_overview_ops::CreativeToolsStatus& status) {
  filling_ = true;
  keys_.clear();
  table_->setRowCount(static_cast<int>(status.tools.size()));
  for (size_t i = 0; i < status.tools.size(); ++i) {
    const auto& t = status.tools[i];
    const int r = static_cast<int>(i);
    keys_.push_back(t.key);
    table_->setItem(r, 0, cell(t.display_name));
    table_->setItem(r, 1, cell(t.transport + (t.port ? ":" + std::to_string(*t.port) : "")));
    auto* bridge = cell(t.binary_found ? "installed" : "binary missing");
    set_item_tone(bridge, this, t.binary_found ? Tone::kOk : Tone::kWarn);
    table_->setItem(r, 2, bridge);
    auto* app = cell(t.app_running ? "running" : "idle");
    set_item_tone(app, this, t.app_running ? Tone::kOk : Tone::kMuted);
    table_->setItem(r, 3, app);
    table_->setItem(r, kEnabledColumn, enabled_item(t.enabled));
    table_->setItem(r, 5, cell(t.gated_flag.empty() ? "-" : t.gated_flag));
    table_->setItem(r, 6, cell(t.binary_path.empty() ? "not found on PATH or in the app directory" : t.binary_path));
  }
  fit_columns(table_, 240);
  fit_rows(table_, 12);
  filling_ = false;
}

void McpTab::show_external(const ca_overview_ops::ExternalMcpStatus& status) {
  filling_ = true;
  keys_.clear();
  table_->setRowCount(static_cast<int>(status.servers.size()));
  for (size_t i = 0; i < status.servers.size(); ++i) {
    const auto& s = status.servers[i];
    const int r = static_cast<int>(i);
    keys_.push_back(s.key);
    auto* name = cell(s.display_name);
    if (!s.notes.empty()) name->setToolTip(qs(s.display_name + ": " + s.notes));
    table_->setItem(r, 0, name);
    auto* launcher = cell(s.launcher_found ? (s.launcher_path.empty() ? "installed" : s.launcher_path)
                                           : "missing in the app's PATH");
    set_item_tone(launcher, this, s.launcher_found ? Tone::kOk : Tone::kWarn);
    table_->setItem(r, 1, launcher);
    auto* auth = cell(ca_overview_ops::external_auth_text(s));
    set_item_tone(auth, this,
                  !s.auth_configured ? Tone::kNormal : *s.auth_configured ? Tone::kOk : Tone::kWarn);
    table_->setItem(r, 2, auth);
    const std::string hint = ca_overview_ops::external_auth_hint(s);
    table_->setItem(r, 3, cell(hint.empty() ? "-" : hint));
    table_->setItem(r, kEnabledColumn, enabled_item(s.enabled));
    table_->setItem(r, 5, cell(s.docs_url.empty() ? "-" : s.docs_url));
  }
  fit_columns(table_, 220);
  fit_rows(table_, 10);
  filling_ = false;
}

void McpTab::set_enabled(int row, bool enabled) {
  if (row < 0 || row >= static_cast<int>(keys_.size()) || scope_.root.empty()) return;
  const std::string key = keys_[static_cast<size_t>(row)];
  const Request request = mcp_set_enabled(family_, scope_.root, key, enabled);
  transport_->send(request.verb, request.path, request.body,
                   [this, key, enabled](const CaReply& reply) {
                     if (!reply.ok()) {
                       refresh();  // put the box back as control has it (this clears the notice)
                       fail(reply, (enabled ? "Enabling " : "Disabling ") + key);
                       return;
                     }
                     set_notice({});
                     show_status(reply.body, false);
                     emit changed();
                   });
}

void McpTab::reapply() {
  if (scope_.root.empty()) return;
  write(mcp_reapply(family_, scope_.root), "Re-applying the MCP configs",
        [this](const std::string& body) { show_status(body, true); });
}

void McpTab::copy_codex_snippet() {
  if (scope_.root.empty() || !snippet_) return;
  transport_->send("GET", codex_snippet_path(scope_.root), {}, [this](const CaReply& reply) {
    if (!reply.ok()) {
      fail(reply, "The Codex snippet");
      return;
    }
    std::string snippet;
    parse_json_string(reply.body, snippet);
    if (snippet.find_first_not_of(" \t\r\n") == std::string::npos) {
      snippet_->clear();
      snippet_->hide();
      set_notice("No creative tools are currently enabled for this workspace.", Tone::kError);
      return;
    }
    snippet_->setPlainText(qs(snippet));
    snippet_->show();
    if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(qs(snippet));
    set_notice("Copied the Codex TOML snippet to the clipboard.", Tone::kOk);
  });
}

PluginsTab::PluginsTab(CaTransport* transport, QWidget* parent) : SettingsTabBase(transport, parent) {
  QWidget* pw = page_widget();
  QVBoxLayout* grants_card = nullptr;
  page()->addWidget(make_card(pw, QStringLiteral("Plugin permission grants"), &grants_card));
  grants_card->addWidget(muted_label(pw, QStringLiteral(
      "Plugins start with no permissions. A change writes the complete grant set for that plugin.")));
  table_ = make_table(pw, {QStringLiteral("Plugin"), QStringLiteral("Permission"), QStringLiteral("Granted")},
                      "caSettingsPluginsTable");
  table_->setTextElideMode(Qt::ElideMiddle);
  grants_card->addWidget(table_);
  connect(table_, &QTableWidget::itemChanged, this, [this](QTableWidgetItem* item) {
    if (filling_ || item->column() != 2) return;
    const int row = item->row();
    if (row < 0 || row >= static_cast<int>(rows_.size())) return;
    const auto [plugin_index, permission] = rows_[static_cast<size_t>(row)];
    if (permission.empty() || plugin_index < 0 || plugin_index >= static_cast<int>(plugins_.size())) return;
    const std::string name = plugins_[static_cast<size_t>(plugin_index)].name;
    const bool granted = item->checkState() == Qt::Checked;
    QTimer::singleShot(0, this, [this, name, permission, granted] {
      write_grant(name, permission, granted);
    });
  });

  QVBoxLayout* clipper_card = nullptr;
  page()->addWidget(make_card(pw, QStringLiteral("Web clipper connection"), &clipper_card));
  clipper_card->addWidget(muted_label(pw, QStringLiteral(
      "The browser extension posts to this loopback endpoint with the bearer token below.")));
  auto* endpoint_row = new QHBoxLayout();
  endpoint_ = new QLineEdit(pw);
  endpoint_->setObjectName("caSettingsClipperEndpoint");
  endpoint_->setReadOnly(true);
  auto* copy_endpoint = new QPushButton(QStringLiteral("Copy endpoint"), pw);
  copy_endpoint->setObjectName("caSettingsClipperCopyEndpoint");
  endpoint_row->addWidget(endpoint_, 1);
  endpoint_row->addWidget(copy_endpoint);
  clipper_card->addLayout(endpoint_row);
  auto* token_row = new QHBoxLayout();
  token_ = new QLineEdit(pw);
  token_->setObjectName("caSettingsClipperToken");
  token_->setReadOnly(true);
  token_->setEchoMode(QLineEdit::Password);
  reveal_ = new QPushButton(QStringLiteral("Show token"), pw);
  reveal_->setObjectName("caSettingsClipperReveal");
  reveal_->setCheckable(true);
  auto* copy_token = new QPushButton(QStringLiteral("Copy token"), pw);
  copy_token->setObjectName("caSettingsClipperCopyToken");
  token_row->addWidget(token_, 1);
  token_row->addWidget(reveal_);
  token_row->addWidget(copy_token);
  clipper_card->addLayout(token_row);
  connect(reveal_, &QPushButton::toggled, this, [this](bool shown) {
    token_->setEchoMode(shown ? QLineEdit::Normal : QLineEdit::Password);
    reveal_->setText(shown ? QStringLiteral("Hide token") : QStringLiteral("Show token"));
  });
  connect(copy_endpoint, &QPushButton::clicked, this, [this] {
    if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(endpoint_->text());
    set_notice("Copied the web-clipper endpoint.", Tone::kOk);
  });
  connect(copy_token, &QPushButton::clicked, this, [this] {
    if (auto* clipboard = QGuiApplication::clipboard()) clipboard->setText(token_->text());
    set_notice("Copied the web-clipper token.", Tone::kOk);
  });
  page()->addStretch(1);
}

void PluginsTab::refresh() {
  ++generation_;
  set_notice({});
  endpoint_->clear();
  token_->clear();
  load(kPluginsPath, "Plugin grants", [this](const std::string& body) { show_plugins(body); });
  load(kClipperStatusPath, "Web clipper status", [this](const std::string& body) { show_clipper(body); });
}

void PluginsTab::show_plugins(const std::string& body) {
  if (!parse_plugins(body, plugins_)) {
    set_notice("Plugin grants: control sent a reply this screen cannot read.", Tone::kError);
    return;
  }
  filling_ = true;
  rows_.clear();
  table_->setRowCount(0);
  for (size_t index = 0; index < plugins_.size(); ++index) {
    const auto& plugin = plugins_[index];
    const std::vector<std::string> permissions =
        plugin.has_manifest && !plugin.permissions.empty() ? plugin.permissions : std::vector<std::string>{};
    const size_t count = std::max<size_t>(1, permissions.size());
    for (size_t n = 0; n < count; ++n) {
      const int row = table_->rowCount();
      table_->insertRow(row);
      auto* name = cell(n == 0 ? plugin.name + (plugin.version.empty() ? "" : " " + plugin.version) : "");
      name->setToolTip(qs(plugin.description + (plugin.directory.empty() ? "" : "\n" + plugin.directory)));
      table_->setItem(row, 0, name);
      const std::string permission = n < permissions.size() ? permissions[n] : "";
      table_->setItem(row, 1, cell(permission.empty() ? (plugin.error.empty() ? "No permissions requested" : plugin.error)
                                                     : permission));
      if (!permission.empty()) {
        const bool granted = std::find(plugin.granted.begin(), plugin.granted.end(), permission) != plugin.granted.end();
        auto* item = new QTableWidgetItem(granted ? QStringLiteral("granted") : QStringLiteral("not granted"));
        item->setFlags(Qt::ItemIsEnabled | Qt::ItemIsSelectable | Qt::ItemIsUserCheckable);
        item->setCheckState(granted ? Qt::Checked : Qt::Unchecked);
        table_->setItem(row, 2, item);
      } else {
        table_->setItem(row, 2, cell("-"));
      }
      rows_.push_back({static_cast<int>(index), permission});
    }
  }
  fit_columns(table_, 280);
  fit_rows(table_, 12);
  filling_ = false;
}

void PluginsTab::show_clipper(const std::string& body) {
  ClipperStatus status;
  if (!parse_clipper_status(body, status)) {
    set_notice("Web clipper status: control sent a reply this screen cannot read.", Tone::kError);
    return;
  }
  endpoint_->setText(qs(clipper_endpoint(status)));
  token_->setText(qs(status.token));
}

void PluginsTab::set_grant(int row, bool granted) {
  if (row < 0 || row >= static_cast<int>(rows_.size())) return;
  const auto [plugin_index, permission] = rows_[static_cast<size_t>(row)];
  if (permission.empty() || plugin_index < 0 || plugin_index >= static_cast<int>(plugins_.size())) return;
  write_grant(plugins_[static_cast<size_t>(plugin_index)].name, permission, granted);
}

void PluginsTab::write_grant(const std::string& name, const std::string& permission, bool granted) {
  auto plugin = std::find_if(plugins_.begin(), plugins_.end(), [&](const PluginRow& row) {
    return row.name == name;
  });
  if (plugin == plugins_.end() || permission.empty()) return;
  const auto found = std::find(plugin->granted.begin(), plugin->granted.end(), permission);
  if (granted && found == plugin->granted.end()) plugin->granted.push_back(permission);
  if (!granted && found != plugin->granted.end()) plugin->granted.erase(found);
  if (grant_writes_in_flight_.count(name)) return;
  flush_grant(name);
}

void PluginsTab::flush_grant(const std::string& name) {
  auto plugin = std::find_if(plugins_.begin(), plugins_.end(), [&](const PluginRow& row) {
    return row.name == name;
  });
  if (plugin == plugins_.end()) return;
  grant_writes_in_flight_.insert(name);
  const auto sent = plugin->granted;
  const Request request = set_plugin_grants(name, sent);
  transport_->send(request.verb, request.path, request.body,
                   [this, name, sent](const CaReply& reply) {
                     grant_writes_in_flight_.erase(name);
                     if (!reply.ok()) {
                       refresh();
                       fail(reply, "Updating grants for " + name);
                       return;
                     }
                     auto current = std::find_if(plugins_.begin(), plugins_.end(), [&](const PluginRow& row) {
                       return row.name == name;
                     });
                     if (current != plugins_.end() && current->granted != sent) {
                       flush_grant(name);
                       return;
                     }
                     refresh();
                     set_notice("Plugin grants saved for " + name + ".", Tone::kOk);
                     emit changed();
                   });
}

}  // namespace rp::dashboard::ca_settings
