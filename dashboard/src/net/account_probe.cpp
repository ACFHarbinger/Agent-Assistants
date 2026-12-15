#include "net/account_probe.hpp"

#include <QEventLoop>

#include "net/api_client.hpp"

namespace rp::dashboard {

void probe_identity(const ParsedControlUrl& url, const QString& token, QObject* context,
                    std::function<void(const account::HealthIdentity&)> done) {
  AuthResolution auth;
  if (!token.isEmpty()) auth.authorization_header = "Bearer " + token.toStdString();
  // A client of its own: the token under test never becomes the app's.
  auto* client = new ApiClient(ApiTarget{url, std::move(auth)}, context);
  ApiRequest request;
  request.path = QStringLiteral("/health");
  request.timeout_ms = 3000;
  client->send(request, client, [client, done = std::move(done)](const ApiResponse& response) {
    client->deleteLater();
    done(account::parse_health_identity(response.status, response.raw_body.toStdString()));
  });
}

account::HealthIdentity probe_identity_now(const ParsedControlUrl& url, const QString& token) {
  account::HealthIdentity out;
  QEventLoop loop;
  probe_identity(url, token, &loop, [&](const account::HealthIdentity& who) {
    out = who;
    loop.quit();
  });
  loop.exec();
  return out;
}

}  // namespace rp::dashboard
