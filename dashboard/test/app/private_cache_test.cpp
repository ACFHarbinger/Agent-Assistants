#include "../screens/ca_tasks/fake_control.hpp"

#include <QBuffer>
#include <QCoreApplication>
#include <QDateTime>
#include <QEventLoop>
#include <QNetworkCacheMetaData>
#include <QNetworkDiskCache>
#include <QNetworkReply>
#include <QTemporaryDir>

#include <functional>
#include <memory>
#include <stdexcept>

using namespace rp::dashboard;

namespace {
void require(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}

ApiResponse await_response(const std::function<void(ApiCallback)>& send) {
  QEventLoop loop;
  ApiResponse result;
  bool completed = false;
  send([&](const ApiResponse& reply) { result = reply; completed = true; loop.quit(); });
  QTimer::singleShot(3000, &loop, &QEventLoop::quit);
  if (!completed) loop.exec();
  require(completed, "request timed out");
  return result;
}

QNetworkDiskCache* attach_cache(ApiClient& client, const QString& dir) {
  auto* nam = client.findChild<QNetworkAccessManager*>();
  require(nam != nullptr, "network manager missing");
  auto* cache = new QNetworkDiskCache(nam);
  cache->setCacheDirectory(dir);
  nam->setCache(cache);
  return cache;
}

void seed_cache(QNetworkDiskCache& cache, const QUrl& url, const QByteArray& private_bytes) {
  QNetworkCacheMetaData meta;
  meta.setUrl(url);
  meta.setExpirationDate(QDateTime::currentDateTimeUtc().addDays(1));
  meta.setRawHeaders({{"Cache-Control", "public, max-age=86400"}});
  auto* item = cache.prepare(meta);
  require(item && item->write(private_bytes) == private_bytes.size(), "seed failed");
  cache.insert(item);
  require(cache.metaData(url).isValid(), "missing seeded cache entry");
}
}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  QTemporaryDir directory;
  require(directory.isValid(), "temporary directory unavailable");
  auto origin = std::make_unique<test::FakeControl>();
  const QByteArray path = "/private/provenance/preview/ref-1?slot=fixture";
  const auto url = QUrl(QStringLiteral("http://127.0.0.1:%1%2").arg(origin->port()).arg(path));
  const QByteArray private_bytes = "test-only-private-preview";
  origin->reply("GET " + path, 200, private_bytes);
  {
    std::unique_ptr<ApiClient> client(origin->make_client(nullptr));
    auto* cache = attach_cache(*client, directory.path());
    auto first = await_response([&](ApiCallback cb) { client->get_bytes(path, cb); });
    require(first.ok && first.raw_body == private_bytes, "preview was not delivered");
    require(!cache->metaData(url).isValid(), "preview cached");
    // Install a fresh but obsolete entry to exercise a restart with an older cache.
    seed_cache(*cache, url, private_bytes);
  }
  std::unique_ptr<ApiClient> restarted(origin->make_client(nullptr));
  auto* reopened = attach_cache(*restarted, directory.path());
  require(reopened->metaData(url).isValid(), "stale fixture did not survive restart");
  origin->reply("GET " + path, 423, "{\"error\":\"test-only-private-diagnostic\"}");
  const auto locked = await_response([&](ApiCallback cb) { restarted->get_bytes(path, cb); });
  require(locked.status == 423 && !locked.ok && origin->count("GET", path) == 2, "stale preview reused");
  require(!reopened->metaData(url).isValid(), "obsolete cache entry survived relock");
  require(locked.raw_body.isEmpty() && locked.json.isNull() && !locked.error.contains("test-only") &&
          !locked.transport_error.contains("slot="), "private diagnostic retained");

  QByteArray streamed;
  const auto denied = await_response([&](ApiCallback cb) {
    auto* buffer = new QBuffer(&streamed);
    buffer->open(QIODevice::WriteOnly);
    auto* reply = restarted->get_to_device(path, buffer, {}, cb);
    require(reply->request().attribute(QNetworkRequest::CacheLoadControlAttribute).toInt() ==
                QNetworkRequest::AlwaysNetwork &&
            !reply->request().attribute(QNetworkRequest::CacheSaveControlAttribute).toBool(),
            "streaming request permitted network cache");
  });
  require(!denied.ok && denied.status == 423 && streamed.isEmpty() && denied.json.isNull(),
          "locked preview leaked through streaming");
  // Outstanding replies belong to the unlocked screen. Destroying its context on
  // relock must also prevent late completions from repopulating a cleared view.
  auto unlocked_screen = std::make_unique<QObject>();
  bool stale_callback = false;
  ApiRequest request;
  request.path = path;
  origin->reply("GET " + path, 200, private_bytes);
  origin->delay("GET " + path, 20);
  restarted->send(request, unlocked_screen.get(), [&](const ApiResponse&) { stale_callback = true; });
  unlocked_screen.reset();
  QEventLoop delivered;
  QObject::connect(restarted->findChild<QNetworkAccessManager*>(), &QNetworkAccessManager::finished,
                   &delivered, &QEventLoop::quit);
  QTimer::singleShot(3000, &delivered, &QEventLoop::quit);
  delivered.exec();
  require(!stale_callback && origin->count("GET", path) == 4, "a late reply repopulated a closed view");

  const auto endpoint = restarted->target();
  seed_cache(*reopened, url, private_bytes);
  restarted.reset();
  origin.reset();
  ApiClient offline(endpoint);
  auto* cold_cache = attach_cache(offline, directory.path());
  require(cold_cache->metaData(url).isValid(), "cold cache fixture missing");
  const auto unavailable = await_response([&](ApiCallback cb) { offline.get_bytes(path, cb); });
  require(!unavailable.ok && unavailable.raw_body.isEmpty() && unavailable.json.isNull() &&
          !unavailable.transport_error.contains("slot=") && !cold_cache->metaData(url).isValid(),
          "restart without the origin retained private results");
  return 0;
}
