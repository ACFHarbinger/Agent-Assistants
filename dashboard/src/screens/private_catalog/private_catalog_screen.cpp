#include "private_catalog_screen.hpp"

#include <QApplication>
#include <optional>
#include <utility>
#include <QCheckBox>
#include <QElapsedTimer>
#include <QFileInfo>
#include <QHideEvent>
#include <QHostAddress>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QShowEvent>
#include <QSignalBlocker>
#include <QTimer>
#include <QVBoxLayout>

#include <filesystem>

#include "core/local_account.hpp"
#include "private_catalog_workspace.hpp"

namespace rp::dashboard::private_catalog {
namespace {

namespace fs = std::filesystem;

fs::path walk_for_file(fs::path cursor, const fs::path& relative) {
  for (int i = 0; i < 8 && !cursor.empty(); ++i) {
    std::error_code ec;
    const fs::path candidate = cursor / relative;
    if (fs::is_regular_file(candidate, ec)) return candidate;
    const fs::path parent = cursor.parent_path();
    if (parent.empty() || parent == cursor) break;
    cursor = parent;
  }
  return {};
}

fs::path host_checkout(const fs::path& start) {
  fs::path cursor = start;
  for (int i = 0; i < 8 && !cursor.empty(); ++i) {
    std::error_code ec;
    if (fs::is_regular_file(cursor / "game" / "project.godot", ec) &&
        fs::is_directory(cursor / "pipeline", ec)) {
      return cursor;
    }
    const fs::path parent = cursor.parent_path();
    if (parent.empty() || parent == cursor) break;
    cursor = parent;
  }
  const char* env = std::getenv("ROGUE_PLAY_HOST_ROOT");
  if (env != nullptr && env[0] != '\0') return fs::path(env);
  return {};
}

ApiRequest post(const QString& route, const QJsonObject& body, const QByteArray& lease = {}) {
  ApiRequest request;
  request.path = QStringLiteral("/private/provenance/") + route;
  request.verb = "POST";
  request.content_type = "application/json";
  request.body = QJsonDocument(body).toJson(QJsonDocument::Compact);
  request.parse_json = route != "preview";
  request.timeout_ms = route == "watch" ? 0 : 8000;
  if (!lease.isEmpty()) request.headers.append({"X-Catalog-Lease", lease});
  return request;
}

bool valid_lease(const QByteArray& token) {
  if (token.isEmpty() || token.size() > 256) return false;
  for (char c : token) {
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
  }
  return true;
}

std::optional<ApiTarget> launch_target(ApiClient* api) {
  if (!api) return std::nullopt;
  const auto token = qgetenv("RP_CATALOG_SESSION_TOKEN");
  auto target = api->target();
  const auto host = QString::fromStdString(target.url.host);
  if (!QHostAddress(host).isLoopback() || !valid_lease(token) ||
      QByteArray::fromStdString(target.url.origin) != qgetenv("RP_CATALOG_SESSION_ORIGIN")) {
    return std::nullopt;
  }
  target.auth = {false, "Bearer " + token.toStdString(), {}, {}};
  return target;
}

// The client is pinned to one authenticated origin. A late unlock can still be
// revoked after the requesting widget has closed or changed its control target.
void retire(ApiClient* client, const QByteArray& lease) {
  if (!valid_lease(lease)) {
    client->deleteLater();
    return;
  }
  client->send(post("lock", {}, lease), client,
               [client](const ApiResponse&) { client->deleteLater(); });
}

QLabel* text_label(QWidget* parent) {
  auto* label = new QLabel(parent);
  label->setTextFormat(Qt::PlainText);
  label->setWordWrap(true);
  return label;
}
}  // namespace

PrivateCatalogWidget::PrivateCatalogWidget(QWidget* parent) : QWidget(parent) {
  curator_layout_ = new QVBoxLayout(this);
  auto* toolbar = new QHBoxLayout;
  status_ = text_label(this);
  status_->setObjectName("catalogStatus");
  status_->setText(locked_label());
  toolbar->addWidget(status_, 1);
  unlock_ = new QPushButton(tr("Unlock catalog"), this);
  unlock_->setObjectName("catalogUnlock");
  toolbar->addWidget(unlock_);
  lock_ = new QPushButton(tr("Relock"), this);
  lock_->setObjectName("catalogRelock");
  lock_->setToolTip(tr("Lock the catalog"));
  lock_->hide();
  toolbar->addWidget(lock_);
  access_box_ = new QCheckBox(tr("Catalog access"), this);
  access_box_->setObjectName("catalogAccess");
  access_box_->setToolTip(tr("This account may open the reference catalog on this machine."));
  access_box_->hide();
  toolbar->addWidget(access_box_);
  curator_layout_->addLayout(toolbar);
  curator_layout_->addStretch(1);

  expiry_ = new QTimer(this);
  expiry_->setSingleShot(true);
  expiry_->setTimerType(Qt::PreciseTimer);
  connect(expiry_, &QTimer::timeout, this, [this] { close_session(tr("Locked · Session expired")); });
  connect(unlock_, &QPushButton::clicked, this, &PrivateCatalogWidget::unlock);
  connect(lock_, &QPushButton::clicked, this, &PrivateCatalogWidget::relock);
  connect(access_box_, &QCheckBox::toggled, this, [this](bool on) {
    local_access_ = on;
    if (on_access_) on_access_(on);
    if (!on) {
      relock();
      return;
    }
    consider_auto_unlock();
  });
}

PrivateCatalogWidget::~PrivateCatalogWidget() { relock(); }

void PrivateCatalogWidget::set_api(ApiClient* api) {
  if (api == api_) return;
  if (api_) disconnect(api_, nullptr, this, nullptr);
  relock();
  api_ = api;
  if (api) {
    connect(api, &ApiClient::target_changed, this, &PrivateCatalogWidget::relock);
    connect(api, &QObject::destroyed, this, &PrivateCatalogWidget::relock);
  }
}

void PrivateCatalogWidget::apply_local_access(bool access, const std::string& key_file,
                                              std::function<void(bool)> on_change) {
  local_gate_ = true;
  local_access_ = access;
  key_path_ = key_file;
  on_access_ = std::move(on_change);
  access_box_->show();
  unlock_->hide();
  {
    const QSignalBlocker block(access_box_);
    access_box_->setChecked(access);
  }
  if (isVisible()) consider_auto_unlock();
}

void PrivateCatalogWidget::consider_auto_unlock() {
  if (!local_gate_ || pinned_) return;
  if (!catalog_auto_unlocks(local_access_, inspect_catalog_key(key_path_))) {
    status_->setText(local_access_ ? tr("Locked · Catalog key is not available")
                                   : tr("Locked · Private catalog"));
    return;
  }
  unlock();
}

std::optional<ApiTarget> catalog_target_from_env() {
  const auto origin = qgetenv("RP_CATALOG_SESSION_ORIGIN");
  const auto token = qgetenv("RP_CATALOG_SESSION_TOKEN");
  if (origin.isEmpty() || !valid_lease(token)) return std::nullopt;
  const auto parsed = validate_control_url(origin.toStdString());
  if (!parsed.ok) return std::nullopt;
  if (!QHostAddress(QString::fromStdString(parsed.url.host)).isLoopback()) return std::nullopt;
  ApiTarget target;
  target.url = parsed.url;
  target.auth = {false, "Bearer " + token.toStdString(), {}, {}};
  return target;
}

bool PrivateCatalogWidget::uses_real_catalog_key() const {
  const fs::path real = catalog_key_path();
  if (key_path_.empty() || real.empty()) return false;
  std::error_code left_ec;
  std::error_code right_ec;
  const fs::path left = fs::weakly_canonical(fs::path(key_path_), left_ec);
  const fs::path right = fs::weakly_canonical(real, right_ec);
  if (left_ec || right_ec) return fs::path(key_path_) == real;
  return left == right;
}

bool PrivateCatalogWidget::start_catalog_server() {
  if (catalog_target_from_env()) return true;
  if (starting_server_ || !uses_real_catalog_key()) return false;
  const QString exe = QCoreApplication::applicationFilePath();
  if (QFileInfo(exe).fileName() != QStringLiteral("ca_dashboard")) return false;
  const fs::path binary(exe.toStdString());
  fs::path script = walk_for_file(binary.parent_path(), fs::path("tools") / "run_catalog_pilot.py");
  if (script.empty()) {
    script = walk_for_file(binary.parent_path(),
                           fs::path("dashboard") / "tools" / "run_catalog_pilot.py");
  }
  if (script.empty()) {
    script = walk_for_file(binary.parent_path(), fs::path("submodules") / "agent-assistants" /
                                                     "dashboard" / "tools" / "run_catalog_pilot.py");
  }
  if (script.empty()) return false;
  const fs::path home = fs::path(key_path_).parent_path();
  fs::path python = home / ".venv" / "bin" / "python";
  std::error_code ec;
  if (!fs::is_regular_file(python, ec)) python = "python3";
  if (catalog_serve_) {
    catalog_serve_->kill();
    catalog_serve_->deleteLater();
    catalog_serve_.clear();
  }
  auto* process = new QProcess(qApp);
  catalog_serve_ = process;
  process->setProcessChannelMode(QProcess::SeparateChannels);
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert(QStringLiteral("RP_PROVENANCE_HOME"), QString::fromStdString(home.string()));
  env.remove(QStringLiteral("CA_DASHBOARD_TOKEN"));
  env.remove(QStringLiteral("PYTHONPATH"));
  const fs::path host = host_checkout(binary.parent_path());
  if (!host.empty()) {
    env.insert(QStringLiteral("ROGUE_PLAY_HOST_ROOT"), QString::fromStdString(host.string()));
  }
  process->setProcessEnvironment(env);
  if (!host.empty()) process->setWorkingDirectory(QString::fromStdString(host.string()));
  starting_server_ = true;
  process->start(QString::fromStdString(python.string()),
                 {QString::fromStdString(script.string()), QStringLiteral("--personal"),
                  QStringLiteral("--serve"), QStringLiteral("--dashboard"), exe,
                  QStringLiteral("--directory"),
                  QString::fromStdString((home / "catalog").string()),
                  QStringLiteral("--key-file"), QString::fromStdString(key_path_)});
  QElapsedTimer timer;
  timer.start();
  QByteArray line;
  while (timer.elapsed() < 45000 && process->state() != QProcess::NotRunning) {
    if (process->canReadLine() || process->waitForReadyRead(200)) {
      if (process->canReadLine()) {
        line = process->readLine().trimmed();
        break;
      }
    }
  }
  starting_server_ = false;
  const QJsonDocument doc = QJsonDocument::fromJson(line);
  const QJsonObject body = doc.object();
  const QByteArray origin = body.value(QStringLiteral("origin")).toString().toUtf8();
  const QByteArray token = body.value(QStringLiteral("token")).toString().toLatin1();
  const QByteArray mode = body.value(QStringLiteral("mode")).toString().toUtf8();
  line.fill('\0');
  if (origin.isEmpty() || !valid_lease(token) ||
      (mode != "personal" && mode != "synthetic")) {
    process->kill();
    process->deleteLater();
    catalog_serve_.clear();
    return false;
  }
  qputenv("RP_PROVENANCE_HOME", QByteArray(home.string().c_str()));
  qputenv("RP_CATALOG_SESSION_ORIGIN", origin);
  qputenv("RP_CATALOG_SESSION_TOKEN", token);
  qputenv("RP_CATALOG_SESSION_MODE", mode);
  return catalog_target_from_env().has_value();
}

std::optional<ApiTarget> PrivateCatalogWidget::session_target() const {
  // A catalog session is the personal server. The art server is used only when
  // a test injected one and the key is a fixture, not the machine catalog.
  if (auto catalog = catalog_target_from_env()) return catalog;
  if (uses_real_catalog_key()) return std::nullopt;
  if (local_gate_) {
    if (!api_) return std::nullopt;
    auto target = api_->target();
    if (!QHostAddress(QString::fromStdString(target.url.host)).isLoopback()) return std::nullopt;
    return target;
  }
  return launch_target(api_);
}

void PrivateCatalogWidget::unlock() {
  if (pinned_) return;
  if (local_gate_ && !local_access_) {
    status_->setText(tr("Locked · Private catalog"));
    return;
  }
  if (!session_target() && uses_real_catalog_key() && !start_catalog_server()) {
    status_->setText(tr("Locked · Catalog unavailable"));
    return;
  }
  auto target = session_target();
  if (!target) {
    status_->setText(local_gate_ ? tr("Locked · Catalog key is not available")
                                 : tr("Open the catalog with the local launcher to unlock."));
    return;
  }
  auto* client = new ApiClient(std::move(*target), qApp);
  pinned_ = client;
  unlock_->hide();
  lock_->show();
  status_->setText(tr("Opening catalog…"));
  QElapsedTimer started;
  started.start();
  client->send(post("unlock", {}), client,
               [guard = QPointer<PrivateCatalogWidget>(this), client, started](const ApiResponse& r) {
    const auto grant = r.json.object();
    const auto lease = grant.value("lease").toString().toLatin1();
    if (!guard || guard->pinned_ != client) {
      retire(client, lease);
      return;
    }
    const auto seconds = grant.value("expires_in").toInt();
    const auto remaining = qint64(seconds) * 1000 - started.elapsed();
    const auto mode = grant.value("mode").toString();
    if (!r.ok || (mode != "personal" && mode != "synthetic") || !valid_lease(lease) ||
        seconds > 300 || remaining <= 0) {
      guard->pinned_ = nullptr;
      guard->close_session(guard->tr("Locked · Catalog unavailable"));
      retire(client, lease);
      return;
    }
    guard->lease_ = lease;
    guard->deadline_ = QDeadlineTimer(remaining, Qt::PreciseTimer);
    guard->expiry_->start(static_cast<int>(remaining));
    guard->status_->setText(mode == "personal" ? guard->tr("Unlocked · Personal catalog")
                                               : guard->tr("Unlocked · Synthetic catalog"));
    guard->workspace_ = new CatalogWorkspace(
        [guard](const QString& route, const QJsonObject& body, ApiCallback done) {
          if (guard) guard->fetch(route, body, std::move(done));
        }, guard, mode == "personal");
    guard->curator_layout_->insertWidget(1, guard->workspace_, 100);
    client->send(post("watch", {}, lease), guard->workspace_, [guard](const ApiResponse&) {
      if (guard) guard->close_session(guard->tr("Locked · Session ended"));
    });
    guard->workspace_->open();
  });
}

void PrivateCatalogWidget::fetch(const QString& route, const QJsonObject& body, ApiCallback done) {
  if (!pinned_ || !workspace_) return;
  if (deadline_.hasExpired()) {
    // Defer widget destruction until the current button/selection handler returns.
    workspace_->hide();
    QTimer::singleShot(0, workspace_, [this] { relock(); });
    return;
  }
  pinned_->send(post(route, body, lease_), workspace_, [this, done = std::move(done)](const ApiResponse& r) {
    if (deadline_.hasExpired() || r.status == 0 || r.status == 401 || r.status == 403 ||
        r.status == 423 || r.status >= 500) {
      close_session(tr("Locked · Session unavailable"));
      return;
    }
    done(r);
  });
}

void PrivateCatalogWidget::close_session(const QString& message) {
  auto* client = pinned_.data();
  pinned_.clear();
  const auto closing_lease = std::exchange(lease_, {});
  expiry_->stop();
  // Delete the entire private widget tree, hence its undo stacks, pixels, item
  // models, drafts and pending callback context, before sending the lock request.
  delete std::exchange(workspace_, nullptr);
  status_->setText(message);
  lock_->hide();
  unlock_->show();
  if (client && !closing_lease.isEmpty()) retire(client, closing_lease);
}

QString PrivateCatalogWidget::locked_label() const {
  const auto mode = qgetenv("RP_CATALOG_SESSION_MODE");
  if (mode == "personal") return tr("Locked · Personal catalog");
  if (mode == "synthetic") return tr("Locked · Synthetic catalog");
  return tr("Locked · Private catalog");
}

void PrivateCatalogWidget::relock() { close_session(locked_label()); }

void PrivateCatalogWidget::hideEvent(QHideEvent* event) {
  relock();
  QWidget::hideEvent(event);
}

void PrivateCatalogWidget::showEvent(QShowEvent* event) {
  QWidget::showEvent(event);
  consider_auto_unlock();
}

PrivateCatalogScreen::PrivateCatalogScreen(QWidget* parent) : widget_(new PrivateCatalogWidget(parent)) {}

ScreenDescriptor PrivateCatalogScreen::descriptor() const {
  return {"private_catalog", "References", "Dataset & Models",
          "Reference library: crawled and collected source art with tiers, sources and curator notes"};
}

void PrivateCatalogScreen::on_activated(const NavigationRequest&) {
  widget_->consider_auto_unlock();
}

}  // namespace rp::dashboard::private_catalog
