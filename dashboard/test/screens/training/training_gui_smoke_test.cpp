// Offscreen GUI smoke for the native dashboard Training screen (#229).
#include "screens/training/training_screen.hpp"

#include <QApplication>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <clocale>
#include <iostream>
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::training;

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  rp::dashboard::ApiClient api(rp::dashboard::ApiTarget{
      rp::dashboard::validate_control_url("http://127.0.0.1:1").url, {}});
  TrainingWidget widget;
  widget.set_api_client(&api);
  widget.resize(1200, 800);
  widget.show();

  bool saw_error = false;
  QObject::connect(&widget, &TrainingWidget::error_occurred, [&saw_error] { saw_error = true; });
  widget.reload();
  for (int i = 0; i < 50; ++i) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    QTest::qWait(20);
  }
  if (!saw_error) {
    std::cerr << "FAIL: expected an error signal against a closed port\n";
    return 1;
  }
  if (!widget.plan().command.empty() || !widget.networks().empty()) {
    std::cerr << "FAIL: no data expected against a closed port\n";
    return 1;
  }

  // A failed GET names its path unchanged: "%2F" is not a placeholder for the status.
  QTcpServer server;
  if (!server.listen(QHostAddress::LocalHost, 0)) {
    std::cerr << "FAIL: no spare loopback port\n";
    return 1;
  }
  QObject::connect(&server, &QTcpServer::newConnection, &server, [&server] {
    while (QTcpSocket* socket = server.nextPendingConnection()) {
      QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket] {
        const QByteArray path = socket->readAll().split(' ').value(1);
        QByteArray body = path == "/training"
                                    ? QByteArray(R"({"dataset_dir":"/srv/lora/set one"})")
                                    : QByteArray(R"({"variants":[]})");
        if (path == "/research/bench/training") body = R"({"runs":[{"name":"demo"},{"name":"empty"}]})";
        if (path == "/research/bench/training/demo/norms")
          body = R"({"name":"demo","warning":"Diagnostic only","epochs":[{"file":"sample","epoch":2,
                    "layers":[{"name":"block","norm":2.5,"stable_rank":1.25}]}]})";
        if (path == "/research/bench/training/empty/norms") body = R"({"name":"empty","epochs":[]})";
        const QByteArray status = path.startsWith("/browse") ? "404 Not Found" : "200 OK";
        socket->write("HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nContent-Length: " +
                      QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        socket->disconnectFromHost();
      });
    }
  });
  rp::dashboard::ApiClient local(rp::dashboard::ApiTarget{
      rp::dashboard::validate_control_url("http://127.0.0.1:" + std::to_string(server.serverPort()))
          .url,
      {}});
  TrainingWidget browsing;
  browsing.set_api_client(&local);
  QStringList errors;
  QObject::connect(&browsing, &TrainingWidget::error_occurred,
                   [&errors](const QString& message) { errors << message; });
  browsing.reload();
  const QString expected = QStringLiteral("GET ") +
                           QString::fromStdString(browse_url("/srv/lora/set one")) +
                           QStringLiteral(" failed (HTTP 404)");
  for (int i = 0; i < 150 && errors.filter(QStringLiteral("/browse")).isEmpty(); ++i)
    QTest::qWait(20);
  if (!errors.contains(expected)) {
    std::cerr << "FAIL: expected \"" << expected.toStdString() << "\", got \""
              << errors.join(QStringLiteral(" | ")).toStdString() << "\"\n";
    return 1;
  }

  auto* tree = browsing.findChild<QTreeWidget*>("epochNorms");
  auto* runs = browsing.findChild<QComboBox*>("normRuns");
  auto* compute = browsing.findChild<QPushButton*>("computeNorms");
  auto* tabs = browsing.findChild<QTabWidget*>();
  if (!tree || !runs || !compute || !tabs || compute->isEnabled()) return 1;
  tabs->setCurrentIndex(tabs->count() - 1);
  for (int i = 0; i < 80 && !compute->isEnabled(); ++i) QTest::qWait(20);
  if (runs->count() != 2 || runs->currentText() != "demo") return 1;
  compute->click();
  for (int i = 0; i < 80 && !compute->isEnabled(); ++i) QTest::qWait(20);
  auto* epoch = tree->topLevelItem(0);
  if (!epoch || !epoch->child(0) || epoch->child(0)->text(1) != "2.5" ||
      epoch->child(0)->text(2) != "1.25") return 1;
  compute->click();
  runs->setCurrentIndex(1);
  compute->click();
  for (int i = 0; i < 80 && !compute->isEnabled(); ++i) QTest::qWait(20);
  if (!compute->isEnabled() || tree->topLevelItemCount() != 0) return 1;

  std::cout << "training_gui_smoke_test OK (offscreen)\n";
  return 0;
}
