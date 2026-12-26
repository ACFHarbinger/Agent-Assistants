// Review, Media and Gallery decode the open image off the GUI thread. While it decodes the
// screen keeps running and shows no wrong picture, and a screen can be closed meanwhile.

#include "screens/ca_tasks/fake_control.hpp"
#include "screens/gallery/gallery_screen.hpp"
#include "screens/media/media_screen.hpp"
#include "screens/review/review_screen.hpp"
#include "support/hold_jobs.hpp"
#include "support/isolated_settings.hpp"
#include "support/stall_meter.hpp"

#include <QApplication>
#include <QBuffer>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QThread>

#include <cstdio>
#include <cstdlib>
#include <functional>
#include <memory>

using rp::dashboard::test::FakeControl;
using rp::dashboard::test::HoldJobs;
using rp::dashboard::test::StallMeter;

namespace {

int failures = 0;

void check(bool ok, const char* screen, const char* what) {
  std::printf("%s: %s: %s\n", ok ? "ok" : "FAIL", screen, what);
  if (!ok) ++failures;
}

QByteArray png(const QColor& colour, const QSize& size = {1000, 500}) {
  QImage image(size, QImage::Format_RGB32);
  image.fill(colour);
  QByteArray bytes;
  QBuffer out(&bytes);
  out.open(QIODevice::WriteOnly);
  image.save(&out, "PNG");
  return bytes;
}

// One screen with two images, a red one open first and a blue one.
struct Screen {
  const char* name;
  QByteArray red_url, blue_url;
  std::function<std::unique_ptr<QWidget>(FakeControl&)> open_red;
  std::function<void(QWidget&)> open_blue;
};

// The picture on show, or a null image.
QImage picture(const QWidget& screen) {
  for (const auto* label : screen.findChildren<QLabel*>())
    if (const auto pixmap = label->pixmap(); pixmap.width() > 200) return pixmap.toImage();
  return {};
}

bool shows(const QWidget& screen, const QColor& colour) {
  const auto image = picture(screen);
  return !image.isNull() && image.pixelColor(image.rect().center()) == colour;
}

void test_screen(const Screen& screen) {
  FakeControl control;
  control.reply("GET " + screen.red_url, 200, png(Qt::red));
  control.reply("GET " + screen.blue_url, 200, png(Qt::blue));
  StallMeter meter;
  const auto replied = [&](const QByteArray& url) {
    const bool asked = meter.pump_until([&] { return control.count("GET", url) > 0; });
    meter.pump_for(200);  // time for the reply to reach the screen
    return asked;
  };

  {
    HoldJobs hold;
    const auto widget = screen.open_red(control);
    check(replied(screen.red_url), screen.name, "the image was requested");
    check(picture(*widget).isNull(), screen.name, "nothing is shown until it is decoded");
    screen.open_blue(*widget);
    check(replied(screen.blue_url), screen.name, "another image can be opened meanwhile");
    hold.release();
    check(meter.pump_until([&] { return !picture(*widget).isNull(); }), screen.name, "the image appears");
    check(shows(*widget, Qt::blue), screen.name, "it is the one opened last");
    meter.pump_for(50);
    check(shows(*widget, Qt::blue), screen.name, "and it stays");
    const auto size = picture(*widget).size();
    check(std::abs(size.width() - 2 * size.height()) <= 1, screen.name, "its shape is kept");
  }
  {
    // An image that takes a while, so that it is being decoded when the screen goes away.
    FakeControl slow;
    slow.reply("GET " + screen.red_url, 200, png(Qt::red, {6000, 3000}));
    HoldJobs hold;
    auto widget = screen.open_red(slow);
    meter.pump_until([&] { return slow.count("GET", screen.red_url) > 0; });
    meter.pump_for(200);
    hold.release();
    QThread::msleep(20);
    widget.reset();
    meter.pump_for(400);  // until the decode is over
    check(true, screen.name, "closing the screen while an image decodes is safe");
  }
}

Screen review() {
  using namespace rp::dashboard::review;
  const auto item = [](const char* name) {
    GridItem image;
    image.library = Library::Concepts;
    image.kind = Kind::Image;
    image.name = name;
    image.rel = name;
    return image;
  };
  const auto url = [](const GridItem& image) {
    return QByteArray::fromStdString(media_file_url(image.library, image.rel, image.worktree));
  };
  const auto red = item("red.png"), blue = item("blue.png");
  return {"Review", url(red), url(blue),
          [red, blue](FakeControl& control) {
            auto widget = std::make_unique<ReviewWidget>();
            widget->set_api_client(control.make_client(widget.get()));
            widget->resize(1280, 900);
            widget->show();
            widget->show_grid_items({red, blue});
            for (int i = 1; i <= 2; ++i)
              if (widget->filtered_items()[size_t(i - 1)].name == "red.png") widget->open_filtered_index(i);
            return widget;
          },
          [](QWidget& widget) {
            auto& screen = static_cast<ReviewWidget&>(widget);
            for (int i = 1; i <= 2; ++i)
              if (screen.filtered_items()[size_t(i - 1)].name == "blue.png") screen.open_filtered_index(i);
          }};
}

Screen media() {
  using namespace rp::dashboard::media;
  return {"Media", "/media/file?root=concepts&path=red.png", "/media/file?root=concepts&path=blue.png",
          [](FakeControl& control) {
            auto widget = std::make_unique<MediaWidget>();
            widget->set_api_client(control.make_client(widget.get()));
            widget->apply_listing_json(R"({"root":"concepts","path":"","dirs":[],"truncated":false,"files":[
              {"name":"red.png","kind":"image","size":1,"mtime":1,"seen":true,"reviewed":false},
              {"name":"blue.png","kind":"image","size":1,"mtime":1,"seen":true,"reviewed":false}]})");
            widget->set_filters_and_sort("", false, "", "name_desc");
            return widget;
          },
          [](QWidget& widget) {
            for (auto* list : widget.findChildren<QListWidget*>())
              if (list->count() == 2) list->setCurrentRow(1);
          }};
}

Screen gallery() {
  using namespace rp::dashboard::gallery;
  return {"Gallery", "/gallery/image?path=red.png", "/gallery/image?path=blue.png",
          [](FakeControl& control) {
            auto widget = std::make_unique<GalleryWidget>();
            widget->set_api_client(control.make_client(widget.get()));
            widget->resize(1200, 800);
            widget->show();
            widget->set_filter_and_sort("", "name_desc");
            widget->apply_listing_json(R"({"path":"","dirs":[],"truncated":false,
              "images":[{"name":"red.png"},{"name":"blue.png"}]})");
            return widget;
          },
          [](QWidget& widget) {
            for (auto* list : widget.findChildren<QListWidget*>())
              if (list->count() == 2) list->setCurrentRow(1);
          }};
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  for (const auto& screen : {review(), media(), gallery()}) test_screen(screen);
  return failures ? 1 : 0;
}
