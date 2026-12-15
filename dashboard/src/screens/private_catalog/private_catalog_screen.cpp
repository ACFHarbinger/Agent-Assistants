#include "private_catalog_screen.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QHideEvent>
#include <QHostAddress>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QLabel>
#include <QProcess>
#include <QProcessEnvironment>
#include <QPushButton>
#include <QShowEvent>
#include <QTimer>
#include <QVBoxLayout>

#include <filesystem>
#include <optional>
#include <utility>

#include "core/local_account.hpp"
#include "core/server_config.hpp"
#include "private_catalog_workspace.hpp"

namespace rp::dashboard::private_catalog {
namespace {

namespace fs = std::filesystem;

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
  curator_layout_->addLayout(toolbar);
  curator_layout_->addStretch(1);

  expiry_ = new QTimer(this);
  expiry_->setSingleShot(true);
  expiry_->setTimerType(Qt::PreciseTimer);
  connect(expiry_, &QTimer::timeout, this, [this] { close_session(tr("Locked · Session expired")); });
  connect(unlock_, &QPushButton::clicked, this, [this] {
    manually_locked_ = false;
    unlock();
  });
  connect(lock_, &QPushButton::clicked, this, [this] {
    manually_locked_ = true;
    relock();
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

void PrivateCatalogWidget::apply_local_access(bool access, const std::string& key_file) {
  const bool changed = !local_gate_ || access != local_access_ || key_file != key_path_;
  local_gate_ = true;
  local_access_ = access;
  key_path_ = key_file;
  if (changed) {
    manually_locked_ = false;
    relock();
  }
  consider_auto_unlock();
}

void PrivateCatalogWidget::consider_auto_unlock() {
  if (local_gate_ && isVisible() && !manually_locked_) unlock();
}

QProcess* PrivateCatalogWidget::make_catalog_server() const {
  const QString exe = QCoreApplication::applicationFilePath();
  std::error_code ec;
  const fs::path app =
      resolve_repo_root(fs::path(exe.toStdString()).parent_path(), fs::current_path(ec));
  const fs::path script = app / "dashboard" / "tools" / "run_catalog_pilot.py";
  if (app.empty() || !fs::is_regular_file(script, ec)) return nullptr;
  const fs::path home = fs::path(key_path_).parent_path();
  fs::path python = home / ".venv" / "bin" / "python";
  const auto configured = qEnvironmentVariable("RP_PROVENANCE_PYTHON").trimmed();
  if (!configured.isEmpty()) {
    python = configured.toStdString();
  } else if (!fs::is_regular_file(python, ec)) {
    python = "python3";
  }
  auto* process = new QProcess(qApp);
  QProcessEnvironment env = QProcessEnvironment::systemEnvironment();
  env.insert(QStringLiteral("RP_PROVENANCE_HOME"), QString::fromStdString(home.string()));
  env.remove(QStringLiteral("CA_DASHBOARD_TOKEN"));
  env.remove(QStringLiteral("PYTHONPATH"));
  const fs::path host = resolve_host_root(app);
  if (!host.empty()) {
    env.insert(QStringLiteral("ROGUE_PLAY_HOST_ROOT"), QString::fromStdString(host.string()));
    process->setWorkingDirectory(QString::fromStdString(host.string()));
  }
  process->setProcessEnvironment(env);
  process->setStandardErrorFile(QProcess::nullDevice());
  process->setProgram(QString::fromStdString(python.string()));
  process->setArguments({QString::fromStdString(script.string()), QStringLiteral("--serve")});
  return process;
}

void PrivateCatalogWidget::start_catalog_server() {
  auto* process = make_catalog_server();
  if (!process) {
    close_session(tr("Locked · Catalog launcher unavailable"));
    return;
  }
  catalog_serve_ = process;
  const auto failed = [this, process] {
    if (catalog_serve_ == process) close_session(tr("Locked · Catalog unavailable"));
  };
  connect(process, &QProcess::errorOccurred, this, failed);
  connect(process, &QProcess::finished, this, failed);
  connect(process, &QProcess::finished, process, &QObject::deleteLater);
  // No timer can reap the pilot after the application event loop exits.
  connect(qApp, &QCoreApplication::aboutToQuit, process, [process] {
    if (process->state() == QProcess::NotRunning) return;
    process->closeWriteChannel();
    if (!process->waitForFinished(1000)) {
      process->kill();
      process->waitForFinished(500);
    }
  });
  auto* timeout = new QTimer(process);
  timeout->setSingleShot(true);
  connect(timeout, &QTimer::timeout, this, failed);
  timeout->start(45000);

  // The personal pilot writes one line, then waits for EOF. Its credentials
  // belong only to the client for this child, never to the app environment.
  connect(process, &QProcess::readyReadStandardOutput, this, [this, process, timeout, failed] {
    if (catalog_serve_ != process || pinned_) return;
    if (process->bytesAvailable() > 4096) return failed();
    if (!process->canReadLine()) return;
    timeout->stop();
    auto line = process->readLine();
    const auto body = QJsonDocument::fromJson(line).object();
    line.fill('\0');
    const auto origin = body.value("origin").toString().toStdString();
    const auto token = body.value("token").toString().toLatin1();
    const auto parsed = validate_control_url(origin);
    if (!parsed.ok || parsed.url.origin != origin || body.value("mode").toString() != "personal" ||
        !QHostAddress(QString::fromStdString(parsed.url.host)).isLoopback() || !valid_lease(token)) {
      return failed();
    }
    open_session({parsed.url, {false, "Bearer " + token.toStdString(), {}, {}}});
  });
  process->start();
}

void PrivateCatalogWidget::stop_catalog_server() {
  auto* process = catalog_serve_.data();
  if (!process) return;
  catalog_serve_.clear();
  disconnect(process, nullptr, this, nullptr);
  if (process->state() == QProcess::NotRunning) {
    process->deleteLater();
    return;
  }
  process->closeWriteChannel();
  QTimer::singleShot(2000, process, [process] {
    if (process->state() == QProcess::NotRunning) process->deleteLater();
    else process->kill();
  });
}

void PrivateCatalogWidget::unlock() {
  if (pinned_ || catalog_serve_) return;
  if (local_gate_ && !local_access_) {
    status_->setText(locked_label());
    return;
  }
  // An explicit launcher must match the current control origin. A normal
  // sign-in never sends private requests or credentials to the art server.
  const bool launched = qEnvironmentVariableIsSet("RP_CATALOG_SESSION_ORIGIN") ||
                        qEnvironmentVariableIsSet("RP_CATALOG_SESSION_TOKEN");
  if (launched || !local_gate_) {
    auto target = launch_target(api_);
    if (!target) {
      status_->setText(tr("Open the catalog with the local launcher to unlock."));
      return;
    }
    open_session(std::move(*target));
    return;
  }
  if (!catalog_auto_unlocks(local_access_, inspect_catalog_key(key_path_))) {
    status_->setText(tr("Locked · Catalog key is not available"));
    return;
  }
  unlock_->hide();
  lock_->show();
  status_->setText(tr("Starting personal catalog…"));
  start_catalog_server();
}

void PrivateCatalogWidget::open_session(ApiTarget target) {
  auto* client = new ApiClient(std::move(target), qApp);
  pinned_ = client;
  unlock_->hide();
  lock_->show();
  status_->setText(tr("Opening catalog…"));
  QElapsedTimer started;
  started.start();
  const bool owned = catalog_serve_ != nullptr;
  client->send(post("unlock", {}), client,
               [guard = QPointer<PrivateCatalogWidget>(this), client, started, owned](const ApiResponse& r) {
    const auto grant = r.json.object();
    const auto lease = grant.value("lease").toString().toLatin1();
    if (!guard || guard->pinned_ != client) {
      if (!owned) retire(client, lease);
      return;
    }
    const auto seconds = grant.value("expires_in").toInt();
    const auto remaining = qint64(seconds) * 1000 - started.elapsed();
    const auto mode = grant.value("mode").toString();
    const bool expected_mode = mode == "personal" || (!owned && mode == "synthetic");
    if (!r.ok || !expected_mode || !valid_lease(lease) ||
        seconds > 300 || remaining <= 0) {
      guard->close_session(guard->tr("Locked · Catalog unavailable"));
      if (!owned) retire(client, lease);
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
  unlock_->setVisible(!local_gate_ || local_access_);
  if (catalog_serve_) {
    // Terminating the private child closes its lease. Do not retry a lock
    // against a port that a crashed child could already have released.
    if (client) client->deleteLater();
    stop_catalog_server();
  } else if (client && !closing_lease.isEmpty()) {
    retire(client, closing_lease);
  }
}

QString PrivateCatalogWidget::locked_label() const {
  if (local_gate_ && !local_access_) return tr("Locked · References are disabled for this account");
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
