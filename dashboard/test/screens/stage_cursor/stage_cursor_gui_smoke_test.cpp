// Offscreen GUI smoke for the Stage Cursor screen (#556).

#include <QApplication>
#include <QBuffer>
#include <QColor>
#include <QElapsedTimer>
#include <QImage>
#include <QNetworkReply>
#include <QString>
#include <QTcpServer>
#include <QTcpSocket>
#include <iostream>
#include <limits>

#include "net/api_client.hpp"
#include "screens/stage_cursor/register.hpp"
#include "screens/stage_cursor/stage_cursor_screen.hpp"
#include "support/isolated_settings.hpp"

namespace {

QByteArray png_bytes(QColor color, int width = 32) {
  QImage image(width, 32, QImage::Format_ARGB32);
  image.fill(color);
  QByteArray bytes;
  QBuffer buffer(&bytes);
  buffer.open(QIODevice::WriteOnly);
  image.save(&buffer, "PNG");
  return bytes;
}

bool delayed_responses() {
  // Hold individual loopback requests to deliver old replies after the new run loads.
  QTcpServer server;
  if (!server.listen(QHostAddress::LocalHost, 0)) return false;
  std::multimap<QByteArray, QTcpSocket*> pending;
  QObject::connect(&server, &QTcpServer::newConnection, &server, [&] {
    while (auto* socket = server.nextPendingConnection()) {
      QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, &pending] {
        if (socket->canReadLine()) pending.emplace(socket->readAll().split(' ').value(1), socket);
      });
    }
  });
  rp::dashboard::ApiClient api(rp::dashboard::ApiTarget{
      rp::dashboard::validate_control_url("http://127.0.0.1:" + std::to_string(server.serverPort())).url, {}});
  auto* network = api.findChild<QNetworkAccessManager*>();
  if (!network) return false;
  int replies = 0;
  QObject::connect(network, &QNetworkAccessManager::finished, &api, [&](QNetworkReply*) { ++replies; });
  auto until = [](auto ready) {
    QElapsedTimer timer;
    timer.start();
    while (!ready() && timer.elapsed() < 2000) QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    return ready();
  };
  auto send = [&](const QByteArray& path, const QByteArray& body, bool ok = true) {
    if (!until([&] { return pending.count(path) > 0; })) return false;
    const auto request = pending.find(path);
    auto* socket = request->second;
    pending.erase(request);
    const int before = replies;
    const QByteArray status = ok ? "200 OK" : "503 Service Unavailable";
    socket->write("HTTP/1.1 " + status + "\r\nConnection: close\r\nContent-Length: " +
                  QByteArray::number(body.size()) + "\r\n\r\n" + body);
    socket->disconnectFromHost();
    return until([&] { return replies > before; });
  };
  rp::dashboard::stage_cursor::StageCursorWidget widget;
  widget.set_api(&api);
  if (!send("/research/runs", R"({"runs":[]})")) return false;
  const QByteArray manifest = R"({"run_id":"new","pipeline":"generation","stages":[
    {"stage_id":"a","preview":"a.png","width":32,"height":32,"scale":1},
    {"stage_id":"b","preview":"b.png","width":32,"height":32,"scale":1},
    {"stage_id":"c","preview":"c.png","start_ms":800,"end_ms":975.5,
     "width":32,"height":32,"scale":1}]})";
  widget.load_live_run("old");
  widget.load_live_run("new");
  if (!send("/research/runs/new/stage-manifest", manifest) ||
      !send("/research/runs/old/stage-manifest", R"({"run_id":"old","stages":[]})") ||
      widget.run_id() != "new") return false;
  const QByteArray preview = "/research/runs/new/stage-preview?file=";
  if (!until([&] { return pending.count(preview + "a.png") == 1; })) return false;
  widget.load_live_run("new");
  if (!send("/research/runs/new/stage-manifest", manifest) ||
      !until([&] { return pending.count(preview + "b.png") == 2; })) return false;
  const auto image = png_bytes(Qt::red);
  if (!send(preview + "a.png", image) || !send(preview + "b.png", image) ||
      widget.left_view()->overlay_drawn()) return false;
  if (!send(preview + "a.png", image) || !send(preview + "b.png", image) ||
      !widget.left_view()->overlay_drawn()) return false;
  auto* slider = widget.findChild<QSlider*>("stageCursorSlider");
  if (!slider || slider->maximum() != 976) return false;
  slider->setValue(900);
  if (!send(preview + "c.png", "failed", false) || widget.left_view()->overlay_drawn()) return false;
  slider->setValue(0);
  widget.load_live_run("failed");
  if (!send("/research/runs/failed/stage-manifest", "{}", false) || widget.run_id() != "new" ||
      !widget.left_view()->overlay_drawn()) return false;
  slider->setValue(900);
  if (widget.left_view()->overlay_drawn() || !send(preview + "c.png", image) ||
      !widget.left_view()->overlay_drawn() || !widget.right_view()->status_text().contains("b / c")) return false;
  widget.load_live_run("other");
  return send("/research/runs/other/stage-manifest", manifest) && widget.run_id() == "new" &&
         widget.load_status().contains("another run");
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);

  auto screen = rp::dashboard::stage_cursor::create_stage_cursor_screen();
  int failures = 0;
  auto check = [&](bool cond, const char* msg) {
    if (!cond) {
      std::cerr << "GUI SMOKE FAIL: " << msg << "\n";
      ++failures;
    }
  };
  check(screen->descriptor().id == "stage-cursor", "descriptor id");
  check(screen->widget() != nullptr, "widget exists");

  auto* typed = dynamic_cast<rp::dashboard::stage_cursor::StageCursorScreen*>(screen.get());
  check(typed != nullptr, "screen type");
  if (typed) {
    auto* widget = typed->stage_widget();
    check(widget->left_view()->view_mode() == "overlay", "demo overlay after alignment");
    check(widget->left_view()->overlay_drawn(), "decoded overlay drawn on demo");
    const QString marks = widget->left_view()->status_text();
    check(marks.contains(QStringLiteral("cached")), "cached mark visible");
    check(marks.contains(QStringLiteral("unsampled")), "unsampled mark visible");
    widget->move_cursor(140.0);
    check(widget->left_view()->status_text().contains(QStringLiteral("140.0")),
          "left view cursor");
    check(widget->right_view()->status_text().contains(QStringLiteral("140.0")),
          "right view cursor");

    const std::string live = R"({
      "schema": "rp-stage-manifest@1",
      "run_id": "live_run",
      "pipeline": "generation",
      "samples": [{"t_ms": 0}, {"t_ms": 100}, {"t_ms": 200}],
      "stages": [
        {"stage_id": "cached-node", "cached": true, "preview": "stages/a.png",
         "coords": {"width": 256, "height": 256, "crop_x": 100, "crop_y": 40,
           "crop_w": 80, "crop_h": 80, "scale": 0.5, "pad_left": 3, "pad_top": 1,
           "pad_right": 7, "pad_bottom": 5}},
        {"stage_id": "short-node", "preview": "stages/b.png", "start_ms": 120, "end_ms": 160,
         "coords": {"width": 256, "height": 256, "crop_x": 100, "crop_y": 40,
           "crop_w": 80, "crop_h": 80, "scale": 0.5, "pad_left": 3, "pad_top": 1,
           "pad_right": 7, "pad_bottom": 5}}
      ]
    })";
    check(widget->load_manifest_json(live), "live manifest json loads");
    check(!widget->left_view()->overlay_drawn(), "no overlay while both previews are missing");
    widget->set_stage_image_bytes(0, png_bytes(QColor(20, 80, 160)));
    check(!widget->left_view()->overlay_drawn(), "first preview cannot stand in for the second");
    widget->set_stage_image_bytes(1, png_bytes(QColor(160, 80, 20), 16));
    check(widget->left_view()->view_mode() == "separate", "do not stretch mismatched previews");
    widget->set_stage_image_bytes(1, png_bytes(QColor(160, 80, 20)));
    check(widget->run_id() == "live_run", "live run id");
    check(widget->left_view()->view_mode() == "overlay", "live overlay after alignment");
    check(widget->left_view()->overlay_drawn(), "decoded overlay drawn on live run");
    check(widget->left_view()->status_text().contains(QStringLiteral("cached")),
          "live cached mark");
    check(widget->left_view()->status_text().contains(QStringLiteral("unsampled")),
          "live unsampled mark");

    const std::string failed = R"({
      "schema": "rp-stage-manifest@1",
      "run_id": "live_run",
      "pipeline": "stitch",
      "samples": [{"t_ms": 0}, {"t_ms": 100}],
      "stages": [
        {"stage_id": "a", "preview": "stages/a.png",
         "coords": {"width": 256, "height": 256, "scale": 1.0}},
        {"stage_id": "b", "preview": "stages/b.png",
         "coords": {"width": 10, "height": 10, "has_transform": false}}
      ]
    })";
    check(widget->load_manifest_json(failed), "failed-alignment manifest loads");
    widget->set_stage_image_bytes(0, png_bytes(QColor(20, 80, 160)));
    widget->set_stage_image_bytes(1, png_bytes(QColor(160, 80, 20)));
    check(widget->left_view()->view_mode() == "separate", "two views when alignment fails");
    check(!widget->left_view()->overlay_drawn(), "overlay refuses to draw when alignment fails");
    const std::string parents = R"({
      "run_id": "different_parents", "pipeline": "generation",
      "stages": [
        {"stage_id":"a", "parent_id":"first", "start_ms":8, "end_ms":4,
         "coords":{"width":32,"height":32,"scale":1}},
        {"stage_id":"b", "parent_id":"second", "coords":{"width":32,"height":32,"scale":1}}
      ]
    })";
    check(widget->load_manifest_json(parents), "manifest with different parent ids loads");
    widget->set_stage_image_bytes(0, png_bytes(QColor(20, 80, 160)));
    widget->set_stage_image_bytes(1, png_bytes(QColor(160, 80, 20)));
    check(!widget->left_view()->overlay_drawn(), "parent ids disagree");
    check(widget->left_view()->status_text().contains(QStringLiteral("a: incomplete")),
          "reversed interval has no timing claim");
    check(widget->load_manifest_json(R"({"run_id":"solo","pipeline":"generation",
          "stages":[{"stage_id":"one","width":32,"height":32,"scale":1}]})"), "one stage loads");
    widget->set_stage_image_bytes(0, png_bytes(QColor(20, 80, 160)));
    check(!widget->left_view()->overlay_drawn(), "a single stage is never an overlay");

    rp::dashboard::stage_cursor::StageCursorWidget other;
    check(other.load_manifest_json(live), "second widget loads the same run");
    widget->load_manifest_json(live);
    widget->move_cursor(175.0);
    widget->move_cursor(std::numeric_limits<double>::infinity());
    check(widget->cursor_ms() == 175.0, "invalid cursor movement ignored");
    other.sync_from_store();
    check(other.cursor_ms() == 175.0, "shared cursor reaches the other open view");

    const std::string later = R"({"run_id":"late","pipeline":"stitch","samples":[1200],
      "stages":[{"stage_id":"a","cached":true,"start_ms":0,"end_ms":9999,"width":32,"height":32,"scale":1},
                {"stage_id":"b","start_ms":10,"end_ms":40,"width":32,"height":32,"scale":1},
                {"stage_id":"c","start_ms":850,"end_ms":950,"width":32,"height":32,"scale":2},
                {"stage_id":"bad","start_ms":9000,"end_ms":8000}]})";
    check(widget->load_manifest_json(later) && other.load_manifest_json(later), "long run loads");
    for (int i = 0; i < 3; ++i) widget->set_stage_image_bytes(i, png_bytes(Qt::red));
    auto* slider = widget->findChild<QSlider*>("stageCursorSlider");
    check(slider && slider->maximum() == 1200, "slider spans valid timings and samples only");
    if (slider) slider->setValue(900);
    check(!widget->left_view()->overlay_drawn() && other.left_view()->status_text().contains("b / c"),
          "all views follow the later pair and repeat its alignment check");
    widget->move_cursor(30);
    check(widget->left_view()->overlay_drawn(), "scrubbing back restores earlier previews");
    check(delayed_responses(), "delayed manifests and same-path previews cannot replace newer loads");
  }
  if (failures == 0) std::cout << "stage_cursor_gui_smoke_test OK\n";
  return failures == 0 ? 0 : 1;
}
