#include "private_catalog_screen.hpp"

#include <QApplication>
#include <optional>
#include <utility>
#include <QElapsedTimer>
#include <QHideEvent>
#include <QHostAddress>
#include <QHBoxLayout>
#include <QLabel>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>

#include "private_catalog_workspace.hpp"

namespace rp::dashboard::private_catalog {
namespace {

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
  lock_->hide();
  toolbar->addWidget(lock_);
  curator_layout_->addLayout(toolbar);
  curator_layout_->addStretch(1);

  expiry_ = new QTimer(this);
  expiry_->setSingleShot(true);
  expiry_->setTimerType(Qt::PreciseTimer);
  connect(expiry_, &QTimer::timeout, this, [this] { close_session(tr("Locked · Session expired")); });
  connect(unlock_, &QPushButton::clicked, this, &PrivateCatalogWidget::unlock);
  connect(lock_, &QPushButton::clicked, this, &PrivateCatalogWidget::relock);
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

void PrivateCatalogWidget::unlock() {
  if (pinned_) return;
  auto target = launch_target(api_);
  if (!target) {
    status_->setText(tr("Open the catalog with the local launcher to unlock."));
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

PrivateCatalogScreen::PrivateCatalogScreen(QWidget* parent) : widget_(new PrivateCatalogWidget(parent)) {}

ScreenDescriptor PrivateCatalogScreen::descriptor() const {
  return {"private_catalog", "Private catalog", "Creation & Pipeline",
          "Reference catalog, curator decisions and evidence tracing."};
}

}  // namespace rp::dashboard::private_catalog
