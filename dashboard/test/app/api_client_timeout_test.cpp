#include "../screens/ca_tasks/fake_control.hpp"

#include <QCoreApplication>
#include <QEventLoop>
#include <QTimer>

#include <functional>
#include <iostream>
#include <stdexcept>

using namespace rp::dashboard;

namespace {
void require(bool ok, const char* message) {
  if (!ok) throw std::runtime_error(message);
}

ApiResponse await_response(const std::function<void(ApiCallback)>& send, int wait_ms) {
  QEventLoop loop;
  ApiResponse result;
  bool completed = false;
  send([&](const ApiResponse& reply) {
    result = reply;
    completed = true;
    loop.quit();
  });
  QTimer::singleShot(wait_ms, &loop, &QEventLoop::quit);
  if (!completed) loop.exec();
  require(completed, "request did not finish");
  return result;
}
}  // namespace

int main(int argc, char** argv) {
  QCoreApplication app(argc, argv);

  require(ApiRequest{}.timeout_ms == kDefaultApiTimeoutMs,
          "ApiRequest defaults to a finite transfer timeout");
  require(kDefaultApiTimeoutMs == 30000, "default timeout matches the CA transport");

  test::FakeControl control;
  require(control.port() != 0, "fake control did not bind");
  auto* api = control.make_client(&control);
  control.reply("GET /health", 200, R"({"ok":true})");
  control.delay("GET /health", 800);

  ApiRequest timed;
  timed.path = "/health";
  timed.timeout_ms = 200;
  const auto hung = await_response(
      [&](ApiCallback cb) { api->send(timed, api, std::move(cb)); }, 2000);
  require(!hung.ok, "a stalled reply is not ok");
  require(hung.timed_out, "a stalled reply reports timed_out");
  require(hung.status == 0, "a timed-out reply has no HTTP status");

  control.delay("GET /health", 80);
  ApiRequest unbounded;
  unbounded.path = "/health";
  unbounded.timeout_ms = 0;  // explicit: this caller needs no transfer timeout
  const auto held = await_response(
      [&](ApiCallback cb) { api->send(unbounded, api, std::move(cb)); }, 2000);
  require(held.ok, "timeout_ms 0 still waits for a delayed reply");

  const auto via_get = await_response(
      [&](ApiCallback cb) { api->get_json("/health", std::move(cb)); }, 2000);
  require(via_get.ok, "get_json uses the finite default and still completes");

  std::cout << "api_client_timeout_test: ok\n";
  return 0;
}
