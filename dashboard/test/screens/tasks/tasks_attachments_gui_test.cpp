// Offscreen Qt 6 test for task attachments in the Tasks screen: thumbnails and note images are
// decoded off the UI thread, a decode that finishes after its task left the screen is dropped,
// and a 50-task list of 4K images never holds the UI thread for 100 ms.
//
// Images are generated here, in a throwaway folder next to the test binary (the build tree, so
// not in a RAM-backed /tmp).

#include <QApplication>
#include <QElapsedTimer>
#include <QEventLoop>
#include <QImage>
#include <QLabel>
#include <QMouseEvent>
#include <QPixmap>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScreen>
#include <QScrollArea>
#include <QScrollBar>
#include <QSemaphore>
#include <QTemporaryDir>
#include <QThread>
#include <QTimer>

#include <algorithm>
#include <atomic>
#include <cstdlib>
#include <filesystem>
#include <functional>
#include <iostream>
#include <thread>

#include "support/isolated_settings.hpp"

#include "screens/tasks/task_image_loader.hpp"
#include "screens/tasks/tasks_screen.hpp"
#include "screens/tasks/tasks_screen_detail.hpp"

using namespace rp::dashboard::tasks;

namespace {

constexpr qint64 kStallLimitMs = 100;

void expect(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    std::exit(1);
  }
}

bool wait_until(const std::function<bool()>& done, int timeout_ms = 30000) {
  QElapsedTimer clock;
  clock.start();
  while (!done()) {
    if (clock.elapsed() > timeout_ms) return false;
    QCoreApplication::processEvents(QEventLoop::AllEvents, 10);
    QThread::msleep(1);
  }
  return true;
}

QString solid_png(const QDir& dir, const QString& rel, const QColor& color) {
  const QString path = dir.filePath(rel);
  QDir().mkpath(QFileInfo(path).path());
  QImage image(640, 320, QImage::Format_RGB32);
  image.fill(color);
  expect(image.save(path, "PNG"), "write a fixture PNG");
  return path;
}

Task task_with(const std::string& id, const std::string& title,
               std::initializer_list<QString> files) {
  Task task;
  task.id = id;
  task.title = title;
  task.created_by = "tester";
  task.created_at = "2026-12-17T00:00:00Z";
  for (const QString& file : files) {
    TaskAttachment attachment;
    attachment.name = QFileInfo(file).fileName().toStdString();
    attachment.file = file.toStdString();
    task.attachments.push_back(std::move(attachment));
  }
  return task;
}

TaskList list_of(std::vector<Task> tasks) {
  TaskList list;
  list.tasks = std::move(tasks);
  return list;
}

// Labels currently showing an image file's pixels. Cards replaced by a rebuild are deleted
// later, so flush those first.
std::vector<QLabel*> shown_images(TasksWidget& widget) {
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  std::vector<QLabel*> out;
  for (auto* label : widget.findChildren<QLabel*>()) {
    if (label->property("image_path").isValid() && !label->pixmap().isNull()) out.push_back(label);
  }
  return out;
}

// A decoder that stops inside the worker until the test lets it go.
struct Gate {
  QSemaphore entered;
  QSemaphore release;
  std::atomic<int> calls{0};
  std::atomic<int> on_gui_thread{0};

  void install(TaskImageLoader& loader) {
    QThread* gui = QThread::currentThread();
    loader.set_decoder([this, gui](const QString& path, const QSize& bound) {
      ++calls;
      if (QThread::currentThread() == gui) ++on_gui_thread;
      entered.release();
      release.acquire();
      return TaskImageLoader::decode_scaled(path, bound);
    });
  }
};

void test_parse() {
  TaskList list;
  expect(parse_task_list_json(R"json({"tasks":[{
      "id":"a1","title":"t","status":"pending",
      "attachments":[{"name":"frame.png","file":"/data/x/01-ab__frame.png","size":12,"sha256":"ab"},
                     {"name":"lost.png","size":3}]},
      {"id":"a2","title":"plain","status":"pending"}]})json",
                              list),
         "parse a list with attachments");
  expect(list.tasks.size() == 2, "two tasks parsed");
  expect(list.tasks[0].attachments.size() == 2, "two attachments parsed");
  expect(list.tasks[0].attachments[0].name == "frame.png", "attachment name");
  expect(list.tasks[0].attachments[0].file == "/data/x/01-ab__frame.png", "attachment file");
  expect(list.tasks[0].attachments[0].size == 12, "attachment size");
  expect(list.tasks[0].attachments[1].file.empty(), "an unresolved attachment has no file");
  expect(list.tasks[1].attachments.empty(), "a task without attachments has none");
}

void test_scaled_off_thread(const QDir& dir) {
  const QString path = solid_png(dir, "scaled.png", Qt::red);
  TaskImageLoader loader;
  QThread* gui = QThread::currentThread();
  std::atomic<bool> decoded_on_gui{false};
  loader.set_decoder([gui, &decoded_on_gui](const QString& file, const QSize& bound) {
    if (QThread::currentThread() == gui) decoded_on_gui = true;
    return TaskImageLoader::decode_scaled(file, bound);
  });
  QObject receiver;
  QImage got;
  bool on_gui = false;
  loader.request(path, QSize(160, 160), &receiver, [&](const QImage& image) {
    got = image;
    on_gui = QThread::currentThread() == gui;
  });
  expect(got.isNull(), "request() returns before anything is decoded");
  expect(wait_until([&] { return loader.delivered() == 1; }), "the decode is delivered");
  expect(on_gui, "the result arrives on the GUI thread");
  expect(!decoded_on_gui, "the file is decoded off the GUI thread");
  expect(got.size() == QSize(160, 80), "the copy is scaled into the bound, keeping its shape");

  bool cached = false;
  loader.request(path, QSize(160, 160), &receiver, [&](const QImage&) { cached = true; });
  expect(!cached, "a cached image is also delivered from the event loop");
  expect(wait_until([&] { return cached; }), "the cached image is delivered");
}

void test_selection_changes_during_shared_delivery(const QDir& dir) {
  const QString path = solid_png(dir, "shared.png", Qt::blue);
  TaskImageLoader loader;
  QObject receiver;
  const QSize size(100, 100);
  bool stale = false, current = false;
  // The card and note share a decode. Delivering the card can rebuild the list
  // before the old note callback runs, even with both receivers still alive.
  loader.request(path, size, &receiver, [&](const QImage&) {
    loader.drop_waiting();
    loader.request(path, size, &receiver, [&](const QImage& image) { current = !image.isNull(); });
  });
  loader.request(path, size, &receiver, [&](const QImage&) { stale = true; });
  expect(wait_until([&] { return current; }), "new selection receives its image");
  expect(!stale && loader.dropped() == 1 && loader.delivered() == 2,
         "remaining callbacks from the old selection are dropped");
}

void test_receiver_gone(const QDir& dir) {
  const QString path = solid_png(dir, "gone.png", Qt::green);
  TaskImageLoader loader;
  Gate gate;
  gate.install(loader);
  auto* receiver = new QObject();
  bool called = false;
  loader.request(path, QSize(100, 100), receiver, [&](const QImage&) { called = true; });
  expect(gate.entered.tryAcquire(1, 10000), "the worker reached the decoder");
  delete receiver;
  gate.release.release();
  expect(wait_until([&] { return loader.pending() == 0; }), "the decode finishes");
  expect(!called && loader.delivered() == 0 && loader.dropped() == 1,
         "a result for a deleted widget is dropped");
}

void test_queued_work_is_skipped(const QDir& dir) {
  TaskImageLoader loader;
  Gate gate;
  gate.install(loader);
  QObject receiver;
  for (int i = 0; i < 6; ++i) {
    loader.request(solid_png(dir, QString("queue/%1.png").arg(i), Qt::blue), QSize(100, 100),
                   &receiver, [](const QImage&) {});
  }
  expect(gate.entered.tryAcquire(2, 10000), "both workers reached the decoder");
  loader.drop_waiting();
  gate.release.release(6);
  expect(wait_until([&] { return loader.pending() == 0; }), "every job settles");
  expect(gate.calls == 2, "decodes that had not started when the list changed never start");
  expect(loader.delivered() == 0 && loader.dropped() == 2,
         "the two that were running are dropped when they finish");
}

void test_task_leaves_the_list(const QDir& dir) {
  const QString path = solid_png(dir, "leaves.png", Qt::yellow);
  TasksWidget widget;
  widget.reset_filters();
  Gate gate;
  gate.install(*widget.image_loader());
  widget.set_task_list(list_of({task_with("a", "with a frame", {path})}));
  expect(gate.entered.tryAcquire(1, 10000), "the card asked for its thumbnail");
  widget.set_task_list(list_of({task_with("b", "another task", {})}));
  gate.release.release();
  expect(wait_until([&] { return widget.image_loader()->pending() == 0; }), "the decode finishes");
  expect(widget.image_loader()->delivered() == 0 && widget.image_loader()->dropped() == 1,
         "a late decode for a task no longer in the list is dropped");
  expect(shown_images(widget).empty(), "no card shows the dropped image");
  expect(gate.on_gui_thread == 0, "the card's image was not decoded on the GUI thread");

  // The same task coming back gets its image.
  widget.set_task_list(list_of({task_with("a", "with a frame", {path})}));
  expect(wait_until([&] { return widget.image_loader()->delivered() == 1; }),
         "the image is delivered once the task is shown again");
  expect(shown_images(widget).size() == 1, "the card shows the image");
}

void test_task_filtered_out(const QDir& dir) {
  const QString path = solid_png(dir, "filtered.png", Qt::cyan);
  TasksWidget widget;
  widget.reset_filters();
  Gate gate;
  gate.install(*widget.image_loader());
  widget.set_task_list(list_of({task_with("a", "with a frame", {path})}));
  expect(gate.entered.tryAcquire(1, 10000), "the card asked for its thumbnail");
  widget.set_filters_and_sort("all", false, "matches nothing", "newest");
  gate.release.release();
  expect(wait_until([&] { return widget.image_loader()->pending() == 0; }), "the decode finishes");
  expect(widget.image_loader()->delivered() == 0 && widget.image_loader()->dropped() == 1,
         "a late decode for a task the search has hidden is dropped");
  widget.reset_filters();
}

void test_note_closed(const QDir& dir) {
  const QString path = solid_png(dir, "note.png", Qt::magenta);
  Task task;
  task.id = "n";
  task.title = "note task";
  task.created_at = "2026-12-17T00:00:00Z";
  task.read_at = "2026-12-17T00:00:01Z";
  NoteDoc doc;
  doc.markdown = "Look:\n\n![frame](" + QUrl::fromLocalFile(path).toString().toStdString() + ")\n";
  task.doc = doc;

  TasksWidget widget;
  widget.reset_filters();
  Gate gate;
  gate.install(*widget.image_loader());
  widget.set_task_list(list_of({task}));
  widget.set_open_task_id("n");
  expect(gate.entered.tryAcquire(1, 10000), "the open note asked for its image");
  QPushButton* hide = nullptr;
  for (auto* button : widget.findChildren<QPushButton*>()) {
    if (button->text() == "Hide note") hide = button;
  }
  expect(hide != nullptr, "the open note has a Hide note button");
  hide->click();
  gate.release.release();
  expect(wait_until([&] { return widget.image_loader()->pending() == 0; }), "the decode finishes");
  expect(widget.image_loader()->delivered() == 0 && widget.image_loader()->dropped() == 1,
         "a late decode for a closed note is dropped");
  expect(gate.on_gui_thread == 0, "the note's image was not decoded on the GUI thread");
}

void test_same_name_two_sets(const QDir& dir) {
  const QString red = solid_png(dir, "set-a/frame.png", Qt::red);
  const QString blue = solid_png(dir, "set-b/frame.png", Qt::blue);
  TasksWidget widget;
  widget.reset_filters();
  widget.set_task_list(list_of({task_with("a", "two sets", {red, blue})}));
  expect(wait_until([&] { return widget.image_loader()->delivered() == 2; }),
         "both files named frame.png are delivered");
  const auto labels = shown_images(widget);
  expect(labels.size() == 2, "two thumbnails are shown");
  for (auto* label : labels) {
    const QImage shown = label->pixmap().toImage();
    const QColor middle = shown.pixelColor(shown.width() / 2, shown.height() / 2);
    const QString from = label->property("image_path").toString();
    expect(middle == QColor(from == red ? Qt::red : Qt::blue),
           "each thumbnail shows the pixels of its own file");
  }
}

void test_unreadable(const QDir& dir) {
  TasksWidget widget;
  widget.reset_filters();
  widget.set_task_list(list_of({task_with("a", "broken", {dir.filePath("not-there.png")})}));
  expect(wait_until([&] {
           for (auto* label : widget.findChildren<QLabel*>()) {
             if (label->text() == "Missing image: not-there.png") return true;
           }
           return false;
         }),
         "an unreadable attachment says which file is missing");
}

void test_small_image_fits_the_window(const QDir& dir) {
  const QString path = solid_png(dir, "full.png", Qt::red);
  TasksWidget widget;
  widget.reset_filters();
  widget.set_task_list(list_of({task_with("a", "full screen", {path})}));
  expect(wait_until([&] { return widget.image_loader()->delivered() == 1; }),
         "the thumbnail is delivered");
  const auto thumbs = shown_images(widget);
  expect(thumbs.size() == 1, "the card shows the thumbnail");
  QMouseEvent click(QEvent::MouseButtonDblClick, QPointF(5, 5), QPointF(5, 5), Qt::LeftButton,
                    Qt::LeftButton, Qt::NoModifier);
  QCoreApplication::sendEvent(thumbs.front(), &click);
  QWidget* view = nullptr;
  for (auto* top : QApplication::topLevelWidgets()) {
    if (top->objectName() == "taskImageWindow" && top->isVisible()) view = top;
  }
  expect(view && !view->isModal(), "a double-click opens an independent inspection window");
  view->resize(900, 600);
  auto* canvas = view->findChild<QWidget*>("taskImageCanvas");
  auto* status = view->findChild<QLabel*>("taskImageZoom");
  expect(canvas && status && wait_until([&] { return !status->text().isEmpty(); }),
         "the source image arrives");
  const auto shown = canvas->grab().toImage();
  expect(shown.pixelColor(1, shown.height() / 2) == Qt::red &&
             shown.pixelColor(1, 0) == Qt::black,
         "small images fill the available width with their aspect ratio intact");
  view->close();
  QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
}

void test_closing_viewer_early(const QDir& dir) {
  const QString path = solid_png(dir, "early.png", Qt::darkRed);
  TaskImageLoader* loader = detail_tasks_screen::viewer_images();
  const int delivered = loader->delivered();
  const int dropped = loader->dropped();
  Gate gate;
  gate.install(*loader);
  auto* view = new detail_tasks_screen::TaskImageWindow(path, "Early", {0.5, 0.5});
  expect(gate.entered.tryAcquire(1, 10000), "the image window asked for its image");
  // The decode is stuck until this fires. Closing must not wait for it.
  constexpr qint64 kDecodeMs = 1500;
  std::thread releaser([&gate] {
    QThread::msleep(kDecodeMs);
    gate.release.release();
  });
  QElapsedTimer clock;
  clock.start();
  delete view;
  const qint64 closing_ms = clock.elapsed();
  releaser.join();
  expect(closing_ms < kDecodeMs / 2, "closing a image window does not wait for its decode");
  expect(wait_until([&] { return loader->pending() == 0; }), "the decode finishes");
  expect(loader->delivered() == delivered && loader->dropped() == dropped + 1,
         "a decode for a closed image window is dropped");
  loader->set_decoder(&TaskImageLoader::decode_scaled);
}

// The longest time the UI thread went without running a 5 ms timer, from just before the list is
// set until every image is on screen and the window has settled.
qint64 worst_stall_ms(TasksWidget& widget, const TaskList& list, int images, qint64& total_ms) {
  QEventLoop loop;
  QElapsedTimer clock;
  clock.start();
  qint64 last = 0, worst = 0, started = -1, finished = -1;
  QTimer beat;
  beat.setTimerType(Qt::PreciseTimer);
  beat.setInterval(5);
  QObject::connect(&beat, &QTimer::timeout, &loop, [&] {
    const qint64 now = clock.elapsed();
    if (started >= 0) worst = std::max(worst, now - last);
    last = now;
    if (started < 0) return;
    // Off-screen cards wait until they are scrolled into view.
    if (auto* area = widget.findChild<QScrollArea*>()) {
      auto* bar = area->verticalScrollBar();
      if (bar->value() < bar->maximum()) bar->setValue(std::min(bar->maximum(), bar->value() + 480));
    }
    if (finished < 0 && widget.image_loader()->delivered() >= images) finished = now;
    if (finished >= 0 && now - finished > 500) loop.quit();
  });
  QTimer::singleShot(400, &loop, [&] {
    last = started = clock.elapsed();
    widget.set_task_list(list);
  });
  QTimer::singleShot(240000, &loop, &QEventLoop::quit);
  beat.start();
  loop.exec();
  expect(finished >= 0, "every 4K image was delivered");
  total_ms = finished - started;
  return worst;
}

void test_no_stall_with_4k_images(const QDir& dir, bool as_notes) {
  constexpr int kTasks = 50;
  const QString base = dir.filePath("4k.png");
  if (!QFileInfo::exists(base)) {
    QImage frame(3840, 2160, QImage::Format_RGB32);
    auto* noise = QRandomGenerator::global();
    for (int y = 0; y < frame.height(); ++y) {
      auto* line = reinterpret_cast<QRgb*>(frame.scanLine(y));
      for (int x = 0; x < frame.width(); ++x) {
        line[x] = qRgb((x / 16) & 255, (y / 9) & 255, static_cast<int>(noise->bounded(24)));
      }
    }
    expect(frame.save(base, "PNG"), "write the 4K fixture");
  }

  std::vector<Task> tasks;
  TasksWidget widget;
  widget.reset_filters();
  for (int i = 0; i < kTasks; ++i) {
    // Hard links: fifty paths to decode, one file on disk.
    const QString path = dir.filePath(QString("%1-%2.png").arg(as_notes ? "note4k" : "card4k").arg(i));
    std::error_code error;
    std::filesystem::create_hard_link(base.toStdString(), path.toStdString(), error);
    expect(!error, "link a 4K fixture");
    const std::string id = "task" + std::to_string(i);
    if (as_notes) {
      Task task = task_with(id, "4K note " + std::to_string(i), {});
      NoteDoc doc;
      doc.markdown = "![frame](" + path.toStdString() + ")\n";
      task.doc = doc;
      widget.set_open_task_id(id);
      tasks.push_back(std::move(task));
    } else {
      tasks.push_back(task_with(id, "4K task " + std::to_string(i), {path}));
    }
  }

  std::atomic<int> on_gui{0};
  QThread* gui = QThread::currentThread();
  widget.image_loader()->set_decoder([gui, &on_gui](const QString& file, const QSize& bound) {
    if (QThread::currentThread() == gui) ++on_gui;
    return TaskImageLoader::decode_scaled(file, bound);
  });
  widget.resize(1280, 900);
  widget.show();

  qint64 total_ms = 0;
  const qint64 worst = worst_stall_ms(widget, list_of(std::move(tasks)), kTasks, total_ms);
  std::cout << kTasks << (as_notes ? " open notes" : " task cards")
            << " with one 3840x2160 PNG each: longest UI-thread gap " << worst
            << " ms, all images shown after " << total_ms << " ms\n";
  expect(on_gui == 0, "no 4K image was decoded on the GUI thread");
  expect(worst < kStallLimitMs, "the UI thread was never held for 100 ms");
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  QTemporaryDir temp(QCoreApplication::applicationDirPath() + "/tasks-images-XXXXXX");
  expect(temp.isValid(), "create a throwaway image folder");
  const QDir dir(temp.path());

  test_parse();
  test_scaled_off_thread(dir);
  test_selection_changes_during_shared_delivery(dir);
  test_receiver_gone(dir);
  test_queued_work_is_skipped(dir);
  test_task_leaves_the_list(dir);
  test_task_filtered_out(dir);
  test_note_closed(dir);
  test_same_name_two_sets(dir);
  test_unreadable(dir);
  test_small_image_fits_the_window(dir);
  test_closing_viewer_early(dir);
  test_no_stall_with_4k_images(dir, /*as_notes=*/false);
  test_no_stall_with_4k_images(dir, /*as_notes=*/true);

  std::cout << "tasks_attachments_gui_test: ALL PASS\n";
  return 0;
}
