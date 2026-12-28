#include "net/api_client.hpp"

#include "core/account.hpp"

#include <QAbstractNetworkCache>
#include <QNetworkReply>
#include <QNetworkRequest>
#include <QPointer>
#include <QUrl>

#include <memory>
#include <utility>

namespace rp::dashboard {

namespace {
bool is_private_provenance(const QUrl& url) {
  const auto path = url.path();
  return path == QStringLiteral("/private/provenance") ||
         path.startsWith(QStringLiteral("/private/provenance/"));
}

void apply_cache_policy(QNetworkRequest& req, QNetworkAccessManager& nam) {
  if (is_private_provenance(req.url())) {
    if (nam.cache()) nam.cache()->remove(req.url());
    req.setRawHeader("Cache-Control", "no-store");
    req.setAttribute(QNetworkRequest::CacheLoadControlAttribute, QNetworkRequest::AlwaysNetwork);
    req.setAttribute(QNetworkRequest::CacheSaveControlAttribute, false);
    req.setAttribute(QNetworkRequest::CookieLoadControlAttribute, QNetworkRequest::Manual);
    req.setAttribute(QNetworkRequest::CookieSaveControlAttribute, QNetworkRequest::Manual);
  }
}
void sanitize_private_error(const QUrl& url, ApiResponse& out) {
  if (!out.ok && is_private_provenance(url)) {
    out.raw_body.clear();
    out.json = {};
    out.error = out.status ? QStringLiteral("Private request failed (HTTP %1)").arg(out.status)
                           : QStringLiteral("Private service unavailable");
    out.transport_error = out.error;
  }
}
}  // namespace

ApiClient::ApiClient(std::filesystem::path data_root, QObject* parent)
    : QObject(parent), data_root_(std::move(data_root)) {
  const auto resolved = resolve_control_url();
  if (resolved.ok) {
    base_url_ = resolved.url;
  } else {
    base_url_ = validate_control_url(kDefaultControlUrl).url;
  }
  refresh_auth();
}

ApiClient::ApiClient(ApiTarget target, QObject* parent)
    : QObject(parent), base_url_(std::move(target.url)), auth_(std::move(target.auth)) {}

void ApiClient::send(const ApiRequest& request, QObject* context, ApiCallback callback) {
  send_request(request.verb, request.path, request.body, request.content_type, request.parse_json,
               std::move(callback), request.headers, nullptr, context, request.timeout_ms);
}

bool ApiClient::set_base_url(const std::string& raw_url, std::string* error_out) {
  const auto res = validate_control_url(raw_url);
  if (!res.ok) {
    if (error_out) *error_out = res.error;
    return false;
  }
  if (base_url_.origin != res.url.origin) {
    base_url_ = res.url;
    // A token belongs to the server it was signed in to: it is never carried to another.
    if (signed_in_ && !auth_.authorization_header.empty()) {
      auth_.authorization_header.clear();
      if (watching_ && !rejected_) {
        rejected_ = true;
        emit session_rejected();
      }
    }
    emit target_changed();
  }
  return true;
}

void ApiClient::set_session(AuthResolution session) {
  const bool changed = session.authorization_header != auth_.authorization_header;
  auth_ = std::move(session);
  signed_in_ = true;
  rejected_ = false;
  if (changed) emit target_changed();
}

// Every reply passes here before its callback.
void ApiClient::inspect_reply(const QString& path, ApiResponse& out) {
  // Bus and board routes are overseer-only; say so in words a partner can act on.
  if (out.status == 403 && auth_.role == "partner" &&
      (path.startsWith(QStringLiteral("/bus/")) || path.startsWith(QStringLiteral("/board/")))) {
    out.error = QStringLiteral("partner accounts cannot use this; bus questions, answers, tasks and the "
                               "project board need an overseer (you are %1)")
                    .arg(QString::fromStdString(auth_.account_name));
  }
  if (!watching_ || rejected_) return;
  if (path == QStringLiteral("/health")) {
    using Kind = account::HealthIdentity::Kind;
    const auto who = account::parse_health_identity(out.status, out.raw_body.toStdString());
    // Accounts gone while we still send a token ends the session too: the server refuses it.
    if (who.kind == Kind::kSignInNeeded ||
        (who.kind == Kind::kNoAccounts && !auth_.authorization_header.empty())) {
      rejected_ = true;
      emit session_rejected();
    }
  } else if (out.status == 401 && !confirming_) {
    // Ask the server who we are before giving up the session.
    confirming_ = true;
    check_health([this](const ApiResponse&) { confirming_ = false; });
  }
}

AuthResolution ApiClient::refresh_auth() {
  if (signed_in_) return auth_;
  auto next = resolve_auth(data_root_);
  const bool changed = next.authorization_header != auth_.authorization_header;
  auth_ = std::move(next);
  if (changed) emit target_changed();
  if (!auth_.error.empty()) {
    emit auth_error(QString::fromStdString(auth_.error));
  }
  return auth_;
}

void ApiClient::get_json(const QString& path, ApiCallback callback) {
  get_json(path, nullptr, std::move(callback));
}

void ApiClient::get_json(const QString& path, QObject* owner, ApiCallback callback) {
  send_request("GET", path, {}, {}, true, std::move(callback), {}, nullptr, owner);
}

void ApiClient::post_json(const QString& path, const QJsonObject& payload, ApiCallback callback) {
  post_json(path, payload, nullptr, std::move(callback));
}

void ApiClient::post_json(const QString& path, const QJsonObject& payload, QObject* owner,
                          ApiCallback callback) {
  send_request("POST", path, QJsonDocument(payload).toJson(QJsonDocument::Compact),
               "application/json", true, std::move(callback), {}, nullptr, owner);
}

void ApiClient::put_json(const QString& path, const QJsonObject& payload, ApiCallback callback) {
  send_request("PUT", path, QJsonDocument(payload).toJson(QJsonDocument::Compact),
               "application/json", true, std::move(callback));
}

void ApiClient::patch_json(const QString& path, const QJsonObject& payload, ApiCallback callback) {
  send_request("PATCH", path, QJsonDocument(payload).toJson(QJsonDocument::Compact),
               "application/json", true, std::move(callback));
}

void ApiClient::delete_json(const QString& path, ApiCallback callback) {
  send_request("DELETE", path, {}, {}, true, std::move(callback));
}

void ApiClient::get_bytes(const QString& path, ApiCallback callback) {
  send_request("GET", path, {}, {}, false, std::move(callback));
}

void ApiClient::post_bytes(const QString& path, const QByteArray& body, const RawHeaders& headers,
                           ApiCallback callback) {
  send_request("POST", path, body, "application/octet-stream", true, std::move(callback), headers);
}

void ApiClient::post_device(const QString& path, QIODevice* device, const RawHeaders& headers,
                            ApiCallback callback) {
  send_request("POST", path, {}, "application/octet-stream", true, std::move(callback), headers,
               device);
}

QNetworkReply* ApiClient::get_to_device(const QString& path, QIODevice* device,
                                        ProgressCallback progress, ApiCallback callback) {
  const QString clean_path = path.startsWith('/') ? path : ("/" + path);
  QNetworkRequest req(QUrl(QString::fromStdString(base_url_.origin) + clean_path));
  req.setRawHeader("Cache-Control", "no-store");
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::ManualRedirectPolicy);
  req.setTransferTimeout(kDefaultApiTimeoutMs);
  apply_cache_policy(req, nam_);
  if (!auth_.authorization_header.empty()) {
    req.setRawHeader("Authorization", QByteArray::fromStdString(auth_.authorization_header));
  }
  QNetworkReply* reply = nam_.get(req);
  reply->setReadBufferSize(1 << 20);  // backpressure: never buffer more than 1 MiB
  device->setParent(reply);
  constexpr qint64 kMaxErrorBody = 64 * 1024;
  auto err_body = std::make_shared<QByteArray>();
  auto write_failed = std::make_shared<bool>(false);

  QObject::connect(reply, &QNetworkReply::readyRead, reply, [reply, device, err_body, write_failed] {
    const int status = reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
    const QByteArray chunk = reply->readAll();
    if (status >= 200 && status < 300) {
      if (!*write_failed && device->write(chunk) != chunk.size()) {
        *write_failed = true;
        reply->abort();
      }
    } else if (err_body->size() < kMaxErrorBody) {
      err_body->append(chunk.left(kMaxErrorBody - err_body->size()));
    }
  });
  if (progress) {
    QObject::connect(reply, &QNetworkReply::downloadProgress, reply,
                     [progress = std::move(progress)](qint64 got, qint64 total) {
                       progress(got, total);
                     });
  }
  QObject::connect(reply, &QNetworkReply::finished, this,
                   [this, reply, device, err_body, write_failed, cb = std::move(callback)]() {
                     ApiResponse out;
                     out.status =
                         reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                     const QByteArray rest = reply->readAll();  // tail not yet seen by readyRead
                     const bool http_ok = out.status >= 200 && out.status < 300;
                     if (http_ok) {
                       if (!*write_failed && !rest.isEmpty() && device->write(rest) != rest.size())
                         *write_failed = true;
                     } else if (err_body->size() < kMaxErrorBody) {
                       err_body->append(rest.left(kMaxErrorBody - err_body->size()));
                     }
                     device->close();
                     if (!http_ok && !err_body->isEmpty()) {
                       out.json = QJsonDocument::fromJson(*err_body);
                     }
                     if (reply->error() == QNetworkReply::NoError && http_ok && !*write_failed) {
                       out.ok = true;
                     } else if (*write_failed) {
                       out.error = QStringLiteral("Cannot write the downloaded data to disk");
                     } else if (out.json.isObject() && out.json.object().contains("error")) {
                       out.error = out.json.object().value("error").toString();
                     } else if (out.status > 0) {
                       out.error = QString("HTTP %1: %2").arg(out.status).arg(reply->errorString());
                     } else {
                       out.error = reply->errorString();
                     }
                     if (!out.ok) out.transport_error = reply->errorString();
                     sanitize_private_error(reply->url(), out);
                     inspect_reply(reply->url().path(), out);
                     reply->deleteLater();
                     if (cb) cb(out);
                   });
  return reply;
}

void ApiClient::check_health(ApiCallback callback) {
  get_json("/health", std::move(callback));
}

void ApiClient::send_request(const QByteArray& verb,
                             const QString& path,
                             const QByteArray& body,
                             const QByteArray& content_type,
                             bool parse_json,
                             ApiCallback callback,
                             const RawHeaders& extra_headers,
                             QIODevice* device,
                             QObject* context,
                             int timeout_ms) {
  const QString clean_path = path.startsWith('/') ? path : ("/" + path);
  const QUrl url(QString::fromStdString(base_url_.origin) + clean_path);
  QNetworkRequest req(url);
  req.setRawHeader("Cache-Control", "no-store");
  req.setAttribute(QNetworkRequest::RedirectPolicyAttribute,
                   QNetworkRequest::ManualRedirectPolicy);
  if (timeout_ms > 0) req.setTransferTimeout(timeout_ms);
  if (!content_type.isEmpty()) {
    req.setHeader(QNetworkRequest::ContentTypeHeader, content_type);
  }
  if (!auth_.authorization_header.empty()) {
    req.setRawHeader("Authorization",
                     QByteArray::fromStdString(auth_.authorization_header));
  }

  for (const auto& h : extra_headers) req.setRawHeader(h.first, h.second);

  apply_cache_policy(req, nam_);

  QNetworkReply* reply = nullptr;
  if (device && verb == "POST") {
    reply = nam_.post(req, device);
    device->setParent(reply);
  } else if (verb == "GET") {
    reply = nam_.get(req);
  } else if (verb == "POST") {
    reply = nam_.post(req, body);
  } else if (verb == "PUT") {
    reply = nam_.put(req, body);
  } else if (verb == "DELETE") {
    reply = nam_.deleteResource(req);
  } else {
    reply = nam_.sendCustomRequest(req, verb, body);
  }

  const bool guarded = context != nullptr;
  QObject::connect(reply, &QNetworkReply::finished, this,
                   [this, reply, parse_json, guarded, timeout_ms, guard = QPointer<QObject>(context),
                    cb = std::move(callback)]() {
                     ApiResponse out;
                     out.status =
                         reply->attribute(QNetworkRequest::HttpStatusCodeAttribute).toInt();
                     if (reply->isOpen()) out.raw_body = reply->readAll();  // not once aborted
                     if (parse_json && !out.raw_body.isEmpty()) {
                       QJsonParseError perr {};
                       out.json = QJsonDocument::fromJson(out.raw_body, &perr);
                     }
                     const bool http_ok = out.status >= 200 && out.status < 300;
                     if (reply->error() == QNetworkReply::NoError && http_ok) {
                       out.ok = true;
                     } else {
                       out.ok = false;
                       const QString server_error =
                           out.json.object().value("error").toString();
                       if (!server_error.isEmpty()) {
                         out.error = server_error;
                       } else if (out.status > 0) {
                         out.error = QString("HTTP %1: %2").arg(out.status).arg(reply->errorString());
                       } else {
                         out.error = reply->errorString();
                       }
                       out.transport_error = reply->errorString();
                       // Qt reports its own transfer-timeout abort as TimeoutError
                       // (OperationCanceledError in older releases).
                       out.timed_out = out.status == 0 && timeout_ms > 0 &&
                                       (reply->error() == QNetworkReply::TimeoutError ||
                                        reply->error() == QNetworkReply::OperationCanceledError);
                     }
                     sanitize_private_error(reply->url(), out);
                     inspect_reply(reply->url().path(), out);
                     reply->deleteLater();
                     if (cb && (!guarded || guard)) cb(out);
                   });
}

}  // namespace rp::dashboard
