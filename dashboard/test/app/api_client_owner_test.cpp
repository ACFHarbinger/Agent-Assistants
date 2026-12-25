#include "../screens/ca_tasks/fake_control.hpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <QJsonObject>
#include <QObject>
#include <QTimer>

#include <iostream>
#include <stdexcept>

using namespace rp::dashboard;

namespace {
void require(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}

void pump(int ms) {
  QEventLoop loop;
  QTimer::singleShot(ms, &loop, &QEventLoop::quit);
  loop.exec();
}
}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);
  test::FakeControl control;
  require(control.port() != 0, "fake control did not bind");
  auto* api = control.make_client(&control);
  control.reply("GET /health", 200, R"({"ok":true})");
  control.reply("POST /health", 200, R"({"ok":true})");
  control.delay("GET /health", 80);
  control.delay("POST /health", 80);

  int live_get = 0;
  int live_post = 0;
  auto* live = new QObject;
  api->get_json("/health", live, [&](const ApiResponse& reply) {
    require(reply.ok, "live GET owner still receives the reply");
    ++live_get;
  });
  api->post_json("/health", QJsonObject{}, live, [&](const ApiResponse& reply) {
    require(reply.ok, "live POST owner still receives the reply");
    ++live_post;
  });
  pump(200);
  require(live_get == 1 && live_post == 1, "owner that stays alive gets both replies");

  int dead_get = 0;
  int dead_post = 0;
  auto* gone = new QObject;
  api->get_json("/health", gone, [&](const ApiResponse&) { ++dead_get; });
  api->post_json("/health", QJsonObject{}, gone, [&](const ApiResponse&) { ++dead_post; });
  delete gone;
  pump(200);
  require(dead_get == 0 && dead_post == 0, "destroyed owner drops GET and POST replies");

  int unguarded = 0;
  api->get_json("/health", [&](const ApiResponse&) { ++unguarded; });
  pump(200);
  require(unguarded == 1, "the original two-argument GET still delivers");

  delete live;
  std::cout << "api_client_owner_test: ok\n";
  return 0;
}
