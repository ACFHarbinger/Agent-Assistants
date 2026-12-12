#include "private_catalog_screen.hpp"

#include <QApplication>
#include <utility>
#include <QElapsedTimer>
#include <QHideEvent>
#include <QHostAddress>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTabWidget>
#include <QTimer>
#include <QUuid>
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

bool local_named_client(ApiClient* api) {
  if (!api || api->auth().authorization_header.empty()) return false;
  const auto host = QString::fromStdString(api->base_url().host);
  return host.compare("localhost", Qt::CaseInsensitive) == 0 || QHostAddress(host).isLoopback();
}

bool valid_lease(const QByteArray& token) {
  if (token.isEmpty() || token.size() > 256) return false;
  for (char c : token) {
    if (!((c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z') ||
          (c >= '0' && c <= '9') || c == '_' || c == '-')) return false;
  }
  return true;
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
  auto* root = new QVBoxLayout(this);
  modes_ = new QTabWidget(this);
  modes_->setObjectName("catalogModes");
  root->addWidget(modes_);

  auto* curator = new QWidget(modes_);
  curator_layout_ = new QVBoxLayout(curator);
  auto* toolbar = new QHBoxLayout;
  status_ = text_label(curator);
  status_->setObjectName("catalogStatus");
  status_->setText(tr("Locked · Synthetic catalog"));
  toolbar->addWidget(status_, 1);
  unlock_ = new QPushButton(tr("Unlock synthetic catalog"), curator);
  unlock_->setObjectName("catalogUnlock");
  toolbar->addWidget(unlock_);
  lock_ = new QPushButton(tr("Relock"), curator);
  lock_->setObjectName("catalogRelock");
  lock_->hide();
  toolbar->addWidget(lock_);
  curator_layout_->addLayout(toolbar);
  curator_layout_->addStretch(1);
  modes_->addTab(curator, tr("Curator"));

  auto* reader = new QWidget(modes_);
  auto* reader_layout = new QVBoxLayout(reader);
  auto* inputs = new QHBoxLayout;
  auto* handle_label = new QLabel(tr("Asset handle"), reader);
  inputs->addWidget(handle_label);
  handle_ = new QLineEdit(reader);
  handle_->setObjectName("catalogReceiptHandle");
  handle_->setPlaceholderText(tr("Opaque asset UUID"));
  handle_->setMaxLength(36);
  handle_label->setBuddy(handle_);
  inputs->addWidget(handle_, 1);
  auto* read = new QPushButton(tr("Read receipt"), reader);
  read->setObjectName("catalogReadReceipt");
  inputs->addWidget(read);
  reader_layout->addLayout(inputs);
  receipt_ = text_label(reader);
  receipt_->setObjectName("catalogReceipt");
  reader_layout->addWidget(receipt_);
  reader_layout->addStretch();
  modes_->addTab(reader, tr("Receipt reader"));

  expiry_ = new QTimer(this);
  expiry_->setSingleShot(true);
  expiry_->setTimerType(Qt::PreciseTimer);
  connect(expiry_, &QTimer::timeout, this, [this] { close_session(tr("Locked · Session expired")); });
  connect(unlock_, &QPushButton::clicked, this, &PrivateCatalogWidget::unlock);
  connect(lock_, &QPushButton::clicked, this, &PrivateCatalogWidget::relock);
  connect(read, &QPushButton::clicked, this, &PrivateCatalogWidget::read_receipt);
  connect(handle_, &QLineEdit::returnPressed, this, &PrivateCatalogWidget::read_receipt);
  connect(handle_, &QLineEdit::textChanged, this, [this] { ++receipt_request_; receipt_->clear(); });
  connect(modes_, &QTabWidget::currentChanged, this, [this] { relock(); });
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
  if (pinned_ || modes_->currentIndex() != 0) return;
  if (!local_named_client(api_)) {
    status_->setText(tr("Connect to local control with a named overseer account to unlock."));
    return;
  }
  auto* client = new ApiClient(api_->target(), qApp);
  pinned_ = client;
  unlock_->hide();
  lock_->show();
  status_->setText(tr("Opening synthetic catalog…"));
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
    if (!r.ok || grant.value("mode").toString() != "synthetic" || !valid_lease(lease) ||
        seconds > 300 || remaining <= 0) {
      guard->pinned_ = nullptr;
      guard->close_session(guard->tr("Locked · Synthetic catalog unavailable for this account"));
      retire(client, lease);
      return;
    }
    guard->lease_ = lease;
    guard->deadline_ = QDeadlineTimer(remaining, Qt::PreciseTimer);
    guard->expiry_->start(static_cast<int>(remaining));
    guard->status_->setText(guard->tr("Unlocked · Synthetic catalog"));
    guard->workspace_ = new CatalogWorkspace(
        [guard](const QString& route, const QJsonObject& body, ApiCallback done) {
          if (guard) guard->fetch(route, body, std::move(done));
        }, guard->modes_->widget(0));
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

void PrivateCatalogWidget::clear_receipt() {
  ++receipt_request_;
  // This editor survives the workspace. clear() leaves a recoverable undo entry.
  handle_->setText({});
  receipt_->clear();
}

void PrivateCatalogWidget::close_session(const QString& message) {
  auto* client = pinned_.data();
  pinned_.clear();
  const auto closing_lease = std::exchange(lease_, {});
  expiry_->stop();
  // Delete the entire private widget tree, hence its undo stacks, pixels, item
  // models, drafts and pending callback context, before sending the lock request.
  delete std::exchange(workspace_, nullptr);
  clear_receipt();
  status_->setText(message);
  lock_->hide();
  unlock_->show();
  if (client && !closing_lease.isEmpty()) retire(client, closing_lease);
}

void PrivateCatalogWidget::relock() { close_session(tr("Locked · Synthetic catalog")); }

void PrivateCatalogWidget::hideEvent(QHideEvent* event) {
  relock();
  QWidget::hideEvent(event);
}

void PrivateCatalogWidget::read_receipt() {
  if (modes_->currentIndex() != 1) return;
  const auto id = QUuid::fromString(handle_->text());
  if (!local_named_client(api_) || id.isNull()) {
    receipt_->setText(tr("Enter a valid asset handle and connect with a named local account."));
    return;
  }
  const auto serial = ++receipt_request_;
  const auto handle = id.toString(QUuid::WithoutBraces);
  receipt_->setText(tr("Reading receipt…"));
  api_->send(post("receipt", {{"asset_handle", handle}}), this, [this, serial, handle](const ApiResponse& r) {
    if (serial != receipt_request_) return;
    const auto row = r.json.object();
    const auto evidence = row.value("evidence").toString();
    if (!r.ok || row.value("schema").toString() != "receipt-v1" ||
        row.value("asset_handle").toString() != handle ||
        (evidence != "observed" && evidence != "attested" && evidence != "gap")) {
      receipt_->setText(tr("Receipt unavailable for this handle or account."));
      return;
    }
    receipt_->setText(tr("%1\nEvidence: %2").arg(handle, evidence));
  });
}

PrivateCatalogScreen::PrivateCatalogScreen(QWidget* parent) : widget_(new PrivateCatalogWidget(parent)) {}

ScreenDescriptor PrivateCatalogScreen::descriptor() const {
  return {"private_catalog", "Private catalog", "Creation & Pipeline",
          "Synthetic reference catalog, curator decisions and evidence tracing."};
}

}  // namespace rp::dashboard::private_catalog
