// Offscreen GUI smoke for the native dashboard Provenance screen (#229).
// The base URL points at a closed port: network failures must surface as the
// error signal, not a crash.
#include "screens/provenance/provenance_screen.hpp"
#include "screens/ca_tasks/fake_control.hpp"

#include <QApplication>
#include <QElapsedTimer>
#include <QTest>
#include <clocale>
#include <iostream>
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::provenance;

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  rp::dashboard::ApiClient api(rp::dashboard::ApiTarget{
      rp::dashboard::validate_control_url("http://127.0.0.1:1").url, {}});
  ProvenanceWidget widget;
  widget.set_api_client(&api);
  widget.resize(1100, 700);
  widget.show();

  bool saw_error = false;
  QObject::connect(&widget, &ProvenanceWidget::error_occurred, [&saw_error] { saw_error = true; });
  widget.reload(40);
  for (int i = 0; i < 50; ++i) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    QTest::qWait(20);
  }
  if (!saw_error) {
    std::cerr << "FAIL: expected an error signal against a closed port\n";
    return 1;
  }
  if (!widget.data().rows.empty() || widget.filtered_indices().size() != 0) {
    std::cerr << "FAIL: no data expected against a closed port\n";
    return 1;
  }

  // A late reload must not replace a newer limit.
  {
    rp::dashboard::test::FakeControl fake;
    fake.reply("GET /provenance?limit=40", 200,
               R"({"rows":[{"asset_id":"old-row"}],"missing":false})");
    fake.reply("GET /provenance?limit=100", 200,
               R"({"rows":[{"asset_id":"new-a"},{"asset_id":"new-b"}],"missing":false})");
    fake.delay("GET /provenance?limit=40", 250);
    ProvenanceWidget late;
    late.set_api_client(fake.make_client(&late));
    late.show();
    late.reload(40);
    late.reload(100);
    QElapsedTimer clock;
    clock.start();
    while (fake.count("GET", "/provenance?limit=100") < 1 && clock.elapsed() < 2000) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
      QTest::qWait(10);
    }
    clock.restart();
    while (clock.elapsed() < 400) {
      QCoreApplication::processEvents(QEventLoop::AllEvents, 20);
      QTest::qWait(10);
    }
    if (late.data().rows.size() != 2) {
      std::cerr << "FAIL: late provenance reload replaced the newer limit\n";
      return 1;
    }
  }

  std::cout << "provenance_gui_smoke_test OK (offscreen)\n";
  return 0;
}
