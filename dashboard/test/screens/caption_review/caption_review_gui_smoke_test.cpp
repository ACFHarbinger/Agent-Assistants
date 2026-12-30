#include "screens/caption_review/caption_review_screen.hpp"
#include "screens/ca_tasks/fake_control.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QBuffer>
#include <QComboBox>
#include <QDialog>
#include <QGraphicsView>
#include <QJsonArray>
#include <QJsonObject>
#include <QLabel>
#include <QListWidget>
#include <QPainter>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTest>
#include <QToolButton>

#include <clocale>

namespace {
void check(bool ok, const char* message) {
  if (!ok) qFatal("%s", message);
}

template <typename T>
T* find(QObject& root, const char* name) {
  auto* item = root.findChild<T*>(name);
  if (!item) qFatal("Missing control %s", name);
  return item;
}

QByteArray picture(QColor color, int width) {
  QImage image(width, width * 3 / 4, QImage::Format_RGB32);
  image.fill(QColor("#24374a"));
  QPainter painter(&image);
  painter.setBrush(color);
  painter.setPen(Qt::NoPen);
  painter.drawEllipse(width / 4, width / 8, width / 2, width / 2);
  painter.end();
  QBuffer buffer;
  buffer.open(QIODevice::WriteOnly);
  check(image.save(&buffer, "PNG"), "encode test image");
  return buffer.data();
}

constexpr auto source = R"({
  "bundle":"test","revision":"r1","brief":"Keep the silhouettes distinct.","approved":null,
  "groups":[
    {"files":["a.png","b.png"],"caption":"study, round shape","approved":null,"warning":true},
    {"files":["c.png"],"caption":"study, rose","approved":true,"warning":false}
  ],
  "audit":{"draft":{"images":3,"with_trigger":3}}
})";

constexpr auto result = R"({
  "bundle":"test","revision":"r2","brief":"Color studies","approved":true,
  "groups":[
    {"files":["a.png"],"caption":"study, round shape","approved":true,"warning":false},
    {"files":["b.png"],"caption":"study, gold","approved":true,"warning":true},
    {"files":["c.png"],"caption":"study, rose","approved":true,"warning":false}
  ],
  "notices":["Check the second group."]
})";
}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");
  rp::dashboard::test::FakeControl server;
  server.reply("GET /caption-review/bundles", 200,
               R"({"bundles":[{"id":"test","label":"Color studies / ready"}]})");
  server.reply("GET /caption-review/load?bundle=test", 200, source);
  for (const auto& file : {QByteArray("a.png"), QByteArray("b.png"), QByteArray("c.png")}) {
    const auto path = "GET /caption-review/image?bundle=test&file=" + file + "&size=";
    const QColor color(file == "a.png" ? "#47d7bd" : file == "b.png" ? "#efb055" : "#df7c91");
    server.reply(path + "thumb", 200, picture(color, 120));
    server.reply(path + "full", 200, picture(color, 1440));
  }
  rp::dashboard::caption_review::CaptionReviewWidget widget;
  widget.set_api_client(server.make_client(&widget));
  widget.resize(1100, 800);
  widget.show();
  widget.activate();
  auto button = [&](const char* name) { return find<QPushButton>(widget, name); };
  auto* rows = find<QListWidget>(widget, "captionGroups");
  auto* grid = find<QListWidget>(widget, "captionReviewGrid");
  auto* filter = find<QComboBox>(widget, "captionFilter");
  auto* shared = find<QPlainTextEdit>(widget, "captionShared");
  auto* edit = find<QPlainTextEdit>(widget, "captionOverride");
  auto* save = button("captionSave");
  auto* status = find<QLabel>(widget, "captionStatus");
  check(QTest::qWaitFor([&] {
    return rows->count() == 2 && grid->count() == 2 && !grid->item(1)->icon().isNull() &&
           !rows->item(1)->icon().isNull();
  }), "load groups and thumbnails");
  check(grid->visualItemRect(grid->item(0)).height() >= grid->iconSize().height(),
        "thumbnail retains its height after asynchronous load");
  check(!widget.dirty() && !save->isEnabled(), "loaded a clean review");
  auto* tokens = find<QLabel>(widget, "captionTokens");
  check(tokens->text().contains("CLIP tokens"), "token count is visible before save");
  check(!tokens->text().contains("over the trainer limit"), "short caption stays under 75");
  if (argc == 3 && QString::fromLocal8Bit(argv[1]) == "--capture")
    check(widget.grab().save(QString::fromLocal8Bit(argv[2])), "capture the isolated widget");

  filter->setCurrentIndex(4);
  check(!rows->item(0)->isHidden() && rows->item(1)->isHidden(), "filter warnings");
  filter->setCurrentIndex(1);
  button("captionRevise")->click();
  check(rows->currentRow() == -1, "empty pending filter after revision");
  filter->setCurrentIndex(3);
  check(rows->currentRow() == 0, "return to revision");
  filter->setCurrentIndex(0);
  shared->setPlainText("changed");
  check(widget.dirty() && save->isEnabled(), "enable saving after editing");
  check(tokens->text().contains("CLIP tokens"), "token count updates as the caption grows");
  QString grown;
  for (int i = 0; i < 80; ++i) grown += "tag ";
  shared->setPlainText(grown);
  check(tokens->text().contains("over the trainer limit"), "grown caption over 75 tokens is flagged");
  button("captionReset")->click();
  check(!widget.dirty() && shared->toPlainText() == "study, round shape", "reset draft after token check");
  shared->setPlainText("changed");
  check(widget.dirty() && save->isEnabled(), "enable saving after editing");
  button("captionReset")->click();
  check(!widget.dirty() && shared->toPlainText() == "study, round shape", "reset draft");
  auto* expand = find<QToolButton>(widget, "captionReviewExpand");
  expand->click();
  check(grid->isHidden(), "grid collapsed");
  expand->click();
  check(QTest::qWaitFor([&] { return grid->visualItemRect(grid->item(0)).isValid(); }),
        "layout expanded grid");
  QTest::mouseClick(grid->viewport(), Qt::LeftButton, Qt::NoModifier,
                    grid->visualItemRect(grid->item(0)).center());
  auto* viewer = find<QDialog>(widget, "captionReviewLightbox");
  auto* canvas = find<QGraphicsView>(*viewer, "captionReviewCanvas");
  check(QTest::qWaitFor([&] { return canvas->sceneRect().width() == 1440; }), "load full image");
  button("captionReviewActual")->click();
  const auto zoom = canvas->transform().m11();
  button("captionReviewZoomIn")->click();
  check(canvas->transform().m11() > zoom, "zoom in");
  button("captionReviewNext")->click();
  check(find<QLabel>(*viewer, "captionReviewFilename")->text().contains("b.png"), "next image");
  button("captionReviewPrevious")->click();
  button("captionReviewNext")->click();
  button("captionReviewOverride")->click();
  edit->setPlainText("study, gold");
  find<QPlainTextEdit>(widget, "captionBrief")->setPlainText("Color studies");
  button("captionApproveBrief")->click();
  button("captionApprove")->click();
  server.reply("POST /caption-review/save", 422, R"({"error":"Group blocked"})");
  save->click();
  check(QTest::qWaitFor([&] { return status->text().contains("Group blocked"); }),
        "show filter refusal");
  check(widget.dirty() && save->isEnabled(), "preserve edits after refusal");
  server.reply("POST /caption-review/save", 200, result);
  save->click();
  check(QTest::qWaitFor([&] { return !widget.dirty() && rows->count() == 3; }),
        "accept saved split");
  check(rows->currentRow() == 1 && shared->toPlainText() == "study, gold",
        "retain selected image after group split");
  check(status->text().contains("Check the second group."), "surface warning");
  for (const auto& req : server.seen()) {
    if (req.method != "POST") continue;
    const auto body = QJsonDocument::fromJson(req.body).object();
    const auto group = body["groups"].toArray().at(0).toObject();
    check(body["revision"] == "r1" && body["approved"].toBool() && group["approved"].toBool(),
          "send approvals and revision");
    check(group["overrides"].toObject()["b.png"] == "study, gold", "send image override");
  }

  // A bundle deep link during load must run once the screen is idle.
  {
    constexpr auto other = R"({
      "bundle":"other","revision":"r1","brief":"Other bundle.","approved":null,
      "groups":[{"files":["d.png"],"caption":"other study","approved":null,"warning":false}]
    })";
    server.reply("GET /caption-review/bundles", 200,
                 R"({"bundles":[{"id":"test","label":"Color studies / ready"},
                                {"id":"other","label":"Other / ready"}]})");
    server.reply("GET /caption-review/load?bundle=other", 200, other);
    server.reply("GET /caption-review/image?bundle=other&file=d.png&size=thumb", 200,
                 picture(QColor("#88aaff"), 120));
    server.reply("GET /caption-review/image?bundle=other&file=d.png&size=full", 200,
                 picture(QColor("#88aaff"), 1440));
    server.delay("GET /caption-review/load?bundle=test", 250);
    rp::dashboard::caption_review::CaptionReviewWidget queued;
    queued.set_api_client(server.make_client(&queued));
    queued.resize(1100, 800);
    queued.show();
    queued.activate("test");
    check(QTest::qWaitFor([&] {
      return server.count("GET", "/caption-review/load?bundle=test") >= 1;
    }), "start the first bundle load");
    queued.activate("other");
    auto* queued_bundles = find<QComboBox>(queued, "captionBundle");
    check(QTest::qWaitFor([&] { return queued_bundles->currentData().toString() == "other"; }),
          "queued bundle deep link loads after the in-flight review");
  }
  return 0;
}
