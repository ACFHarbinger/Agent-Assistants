#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QLabel>
#include <QRegularExpression>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTimer>

#include <cstdlib>
#include <iostream>
#include "support/isolated_settings.hpp"

#include "core/screen.h"
#include "core/url_policy.hpp"
#include "net/api_client.hpp"
#include "screens/overview/overview_screen.hpp"
#include "screens/overview/register.hpp"
#include "ui/frame/screen_status_strip.hpp"

using namespace rp::dashboard::overview;

namespace {

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

void wait_ms(int ms) {
  QElapsedTimer clock;
  clock.start();
  while (clock.elapsed() < ms) QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
}

QString visible_error_text(OverviewWidget* widget) {
  const auto labels = widget->findChildren<QLabel*>();
  for (auto* label : labels) {
    if (label->isVisible() && label->styleSheet().contains("#eb3b5a")) return label->text();
  }
  return {};
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  auto screen = create_overview_screen();
  expect(screen != nullptr && screen->descriptor().id == "overview", "OverviewScreen registered");

  auto* widget = dynamic_cast<OverviewWidget*>(screen->widget());
  expect(widget != nullptr, "OverviewWidget cast");
  widget->resize(960, 640);

  expect(widget->last_updated_text() == QString::fromUtf8("Last updated: —"),
         "initial last-updated placeholder shown before first data load");
  expect(!widget->is_pending_card_emphasized(), "pending card neutral at 0");
  expect(!widget->is_ready_card_emphasized(), "ready card neutral at 0");

  OverviewData sample;
  sample.jobs = {3, 1, 4, 2};
  sample.sets = 2;
  sample.drafts = 5;
  sample.prompts = 8;
  sample.pipeline.push_back({"style", "Style block", "ready", "OK"});
  widget->set_overview_data(sample);
  expect(widget->data().jobs.total() == 10, "overview data applied");
  expect(widget->quick_jump_count() >= 8, "home strip renders quick jumps");
  expect(widget->keyboard_hint_text().contains("Ctrl+K"), "home keyboard hint visible");
  expect(QRegularExpression("^Last updated: \\d{2}:\\d{2}:\\d{2}$")
             .match(widget->last_updated_text())
             .hasMatch(),
         "last-updated label updated to HH:MM:SS on set_overview_data");
  expect(widget->is_pending_card_emphasized(), "pending card emphasized when > 0");
  expect(widget->is_ready_card_emphasized(), "ready card emphasized when > 0");
  expect(widget->minimumSizeHint().width() < 900,
         "OverviewWidget minimumSizeHint().width() stays comfortable (< 900 px)");

  OverviewData zero_actionable = sample;
  zero_actionable.jobs.pending = 0;
  zero_actionable.jobs.ready_for_batch = 0;
  widget->set_overview_data(zero_actionable);
  expect(!widget->is_pending_card_emphasized(), "pending card returns to neutral at 0");
  expect(!widget->is_ready_card_emphasized(), "ready card returns to neutral at 0");

  {
    QTcpServer server;
    expect(server.listen(QHostAddress::LocalHost, 0), "overview fake server binds a spare port");
    int hits = 0;
    QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
      while (QTcpSocket* socket = server.nextPendingConnection()) {
        QObject::connect(socket, &QTcpSocket::readyRead, socket, [&, socket] {
          socket->readAll();
          const int n = ++hits;
          QTimer::singleShot(n == 3 ? 160 : 40, socket, [socket, n] {
            const bool fail = n < 3;
            const QByteArray body = fail ? R"({"error":"overview store is down"})"
                                         : R"({"jobs":{"pending":1,"ready_for_batch":0,"kept":0,"rejected":0},"sets":0,"drafts":0,"prompts":0,"workflows":[],"pipeline":[]})";
            const QByteArray status = fail ? "500 Internal Server Error" : "200 OK";
            socket->write("HTTP/1.1 " + status +
                          "\r\nContent-Type: application/json\r\nContent-Length: " +
                          QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
            socket->disconnectFromHost();
          });
        });
      }
    });
    rp::dashboard::ApiClient api(rp::dashboard::ApiTarget{
        rp::dashboard::validate_control_url("http://127.0.0.1:" +
                                            std::to_string(server.serverPort()))
            .url,
        {}});
    widget->set_api_client(&api);
    widget->show();
    widget->reload();
    wait_ms(200);
    expect(visible_error_text(widget).contains("overview store is down"),
           "failed /overview shows the JSON error text");
    widget->reload();
    widget->reload();
    wait_ms(400);
    auto* strip = widget->findChild<rp::dashboard::common::ScreenStatusStrip*>();
    expect(strip != nullptr, "overview status strip exists");
    expect(hits >= 3, "overlapping overview reloads both reached the fake server");
    expect(strip->state() != rp::dashboard::common::ScreenStatusStrip::State::Loading,
           "a later overview success settles the strip after an earlier failure");
    expect(widget->data().jobs.pending == 1, "later overview success applies the payload");
  }

  // Deep links must decode query values the same way as shell navigation.
  {
    rp::dashboard::NavigationRequest got;
    rp::dashboard::ScreenContext ctx;
    ctx.navigate = [&](const rp::dashboard::NavigationRequest& req) { got = req; };
    screen->attach(ctx);
    widget->jump_to("#/review?dir=foo%2Fbar");
    expect(got.screen_id == "review", "Overview jump navigates to review");
    expect(got.params.count("dir") == 1 && got.params.at("dir") == "foo/bar",
           "Overview jump decodes dir=foo%2Fbar to foo/bar");
  }

  if (const char* port_env = std::getenv("RP_OVERVIEW_LIVE_PORT"); port_env && *port_env) {
    rp::dashboard::ApiClient live(rp::dashboard::ApiTarget{
        rp::dashboard::validate_control_url(std::string("http://127.0.0.1:") + port_env).url, {}});
    widget->set_api_client(&live);
    QEventLoop loop;
    bool ok = false;
    QObject::connect(widget, &OverviewWidget::overview_loaded, &loop, [&](int, int steps) {
      ok = (steps >= 4);
      loop.quit();
    });
    QTimer::singleShot(3000, &loop, &QEventLoop::quit);
    widget->reload();
    loop.exec();
    expect(ok, "OverviewWidget::reload() loaded live /overview");
  }

  std::cout << "overview_gui_smoke_test: ALL PASS\n";
  return 0;
}
