// Exercise the real card and note routes, including the actual painted pixels.
#include <QApplication>
#include <QImage>
#include <QPointer>
#include <QTemporaryDir>
#include <QWheelEvent>
#include <QtTest>

#include "screens/tasks/task_image_loader.hpp"
#include "screens/tasks/tasks_screen.hpp"
#include "screens/tasks/task_image_window.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::tasks;

namespace {

QList<QLabel*> previews(TasksWidget& tasks) {
  QList<QLabel*> result;
  for (auto* item : tasks.findChildren<QLabel*>()) {
    if (item->property("image_path").isValid() && !item->pixmap().isNull()) result << item;
  }
  return result;
}

QWidget* windowFor(const QString& title) {
  for (auto* w : QApplication::topLevelWidgets()) {
    if (w->objectName() == "taskImageWindow" && w->isVisible() && w->windowTitle() == title) return w;
  }
  return nullptr;
}

void wheel(QWidget* canvas, QPoint pos, int delta) {
  QWheelEvent event(pos, canvas->mapToGlobal(pos), {}, QPoint(0, delta), Qt::NoButton,
                    Qt::NoModifier, Qt::NoScrollPhase, false);
  QApplication::sendEvent(canvas, &event);
}

QColor sample(QWidget* canvas, QPoint pos) {
  auto pixels = canvas->grab().toImage();
  return pixels.pixelColor(pos * canvas->devicePixelRatioF());
}

}  // namespace

class TaskImageWindowTest : public QObject {
  Q_OBJECT

 private slots:
  void initTestCase() {
    QVERIFY(folder_.isValid());
    QImage pattern(4096, 2048, QImage::Format_RGB32);
    for (int y = 0; y < pattern.height(); ++y) {
      auto* line = reinterpret_cast<QRgb*>(pattern.scanLine(y));
      for (int x = 0; x < pattern.width(); ++x) {
        // Position in red/green. A one-pixel blue stripe cannot survive an
        // intermediate screen-sized decode followed by an enlargement.
        line[x] = qRgb(x / 16, y / 8, x % 2 ? 255 : 0);
      }
    }
    QVERIFY(pattern.save(path_, "PNG"));
  }

  void thumbnailOpensOriginalAndSurvivesFilter() {
    TasksWidget tasks;
    tasks.reset_filters();
    tasks.resize(1160, 660);
    Task task;
    task.id = "site";
    task.title = "Landscape";
    TaskAttachment file;
    file.name = "World.png";
    file.file = path_.toStdString();
    task.attachments.push_back(file);
    TaskList list;
    list.tasks.push_back(task);
    tasks.set_task_list(list);
    tasks.show();
    QTRY_COMPARE(previews(tasks).size(), 1);
    auto* thumb = previews(tasks).front();
    QCOMPARE(thumb->pixmap().size(), QSize(240, 120));
    QTest::mouseDClick(thumb, Qt::RightButton);
    QVERIFY(!windowFor("World.png"));
    QTest::mouseDClick(thumb, Qt::LeftButton, Qt::NoModifier, QPoint(60, 80));
    QPointer<QWidget> view = windowFor("World.png");
    QVERIFY(view);
    QVERIFY(view->isWindow() && !view->isFullScreen() && !view->isModal());
    view->resize(900, 580);
    tasks.set_filters_and_sort("all", false, "other stuff", "newest");
    QTRY_VERIFY(previews(tasks).isEmpty());
    QVERIFY(view);
    auto* canvas = view->findChild<QWidget*>("taskImageCanvas");
    auto* zoom = view->findChild<QLabel*>("taskImageZoom");
    auto* dims = view->findChild<QLabel*>("taskImageDimensions");
    QVERIFY(canvas && zoom && dims);
    QTRY_COMPARE(dims->text(), QStringLiteral("4096 × 2048 px"));
    QCOMPARE(zoom->text(), QStringLiteral("100%"));
    const QPoint center = canvas->rect().center();
    const auto pixels = canvas->grab().toImage();
    const QPoint middle(pixels.width() / 2, pixels.height() / 2);
    const QColor here = pixels.pixelColor(middle);
    QVERIFY(qAbs(here.red() - 64) <= 1 && qAbs(here.green() - 128) <= 1);
    QCOMPARE(qAbs(here.blue() - pixels.pixelColor(middle + QPoint(1, 0)).blue()), 255);

    const QPoint anchor = center + QPoint(148, 42);
    const auto before = sample(canvas, anchor);
    wheel(canvas, anchor, 120);
    QCOMPARE(zoom->text(), QStringLiteral("125%"));
    QVERIFY(qAbs(sample(canvas, anchor).red() - before.red()) <= 1);
    QVERIFY(qAbs(sample(canvas, anchor).green() - before.green()) <= 1);
    wheel(canvas, anchor, -120);
    QCOMPARE(zoom->text(), QStringLiteral("100%"));

    QTest::mousePress(canvas, Qt::LeftButton, Qt::NoModifier, center);
    const QPoint shifted = center - QPoint(160, 0);
    QMouseEvent move(QEvent::MouseMove, shifted, canvas->mapToGlobal(shifted), Qt::NoButton,
                     Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas, &move);
    QTest::mouseRelease(canvas, Qt::LeftButton, Qt::NoModifier, shifted);
    QVERIFY(sample(canvas, center).red() > here.red() + 6);

    QTest::mouseDClick(canvas, Qt::LeftButton);
    const auto fitted = zoom->text();
    QVERIFY(fitted != "100%");
    view->resize(1120, 780);
    QTRY_VERIFY(zoom->text() != fitted);
    QTest::mouseDClick(canvas, Qt::LeftButton);
    QCOMPARE(zoom->text(), QStringLiteral("100%"));
    view->resize(970, 580);
    QCOMPARE(zoom->text(), QStringLiteral("100%"));
    for (const auto* name : {"taskZoomIn", "taskZoomOut", "taskFit", "taskActualSize",
                             "taskFullScreen", "taskClose"}) {
      auto* action = view->findChild<QPushButton*>(name);
      QVERIFY(action && action->isEnabled());
      action->click();
      if (qstrcmp(name, "taskZoomIn") == 0) QCOMPARE(zoom->text(), QStringLiteral("125%"));
      if (qstrcmp(name, "taskZoomOut") == 0) QCOMPARE(zoom->text(), QStringLiteral("100%"));
      if (qstrcmp(name, "taskFit") == 0) QVERIFY(zoom->text() != "100%");
      if (qstrcmp(name, "taskActualSize") == 0) QCOMPARE(zoom->text(), QStringLiteral("100%"));
      if (qstrcmp(name, "taskFullScreen") == 0) {
        QVERIFY(view->isFullScreen());
        QCOMPARE(action->text(), QStringLiteral("Exit full screen"));
        action->click();
        QVERIFY(!view->isFullScreen());
        QCOMPARE(action->text(), QStringLiteral("Full screen"));
      }
    }
    QTRY_VERIFY(view.isNull());
  }

  void noteImageUsesTheSameViewer() {
    TasksWidget tasks;
    tasks.reset_filters();
    Task task;
    task.id = "note";
    task.title = "Note";
    task.read_at = "2026-12-24T00:00:00Z";
    NoteDoc doc;
    doc.markdown = "![The district](" + path_.toStdString() + ")\n";
    task.doc = doc;
    TaskList list;
    list.tasks.push_back(task);
    tasks.set_open_task_id("note");
    tasks.set_task_list(list);
    tasks.show();
    QTRY_COMPARE(previews(tasks).size(), 1);
    auto* image = previews(tasks).front();
    QCOMPARE(image->pixmap().width(), 760);
    QTest::mouseDClick(image, Qt::LeftButton);
    QPointer<QWidget> view = windowFor("The district");
    QVERIFY(view);
    auto* canvas = view->findChild<QWidget*>("taskImageCanvas");
    auto* zoom = view->findChild<QLabel*>("taskImageZoom");
    QVERIFY(canvas && zoom);
    QTRY_COMPARE(zoom->text(), QStringLiteral("100%"));
    QTRY_VERIFY(view->isActiveWindow());
    QTest::keyClick(canvas, Qt::Key_0);
    QVERIFY(zoom->text() != "100%");
    QTest::keyClick(canvas, Qt::Key_1);
    QCOMPARE(zoom->text(), QStringLiteral("100%"));
    QTest::keyClick(canvas, Qt::Key_Equal);
    QCOMPARE(zoom->text(), QStringLiteral("125%"));
    QTest::keyClick(canvas, Qt::Key_Minus);
    QCOMPARE(zoom->text(), QStringLiteral("100%"));
    QTest::keyClick(canvas, Qt::Key_Escape);
    QTRY_VERIFY(view.isNull());
  }

  void moreAttachmentsLoadOnDemand() {
    TasksWidget tasks;
    tasks.reset_filters();
    Task task;
    task.id = "many";
    task.title = "More images";
    for (int i = 1; i <= 17; ++i) {
      TaskAttachment file;
      file.name = "Plate " + std::to_string(i) + ".png";
      file.file = path_.toStdString();
      task.attachments.push_back(file);
    }
    TaskList list;
    list.tasks.push_back(task);
    tasks.set_task_list(list);
    tasks.show();
    QTRY_COMPARE(previews(tasks).size(), 8);
    auto* more = tasks.findChild<QPushButton*>("taskMoreImages");
    QVERIFY(more && !more->isHidden());
    more->click();
    QTRY_COMPARE(previews(tasks).size(), 16);
    more->click();
    QTRY_COMPARE(previews(tasks).size(), 17);
    QVERIFY(more->isHidden());
    QTest::keyClick(previews(tasks).back(), Qt::Key_Return);
    QPointer<QWidget> view = windowFor("Plate 17.png");
    QVERIFY(view);
    view->close();
    QTRY_VERIFY(view.isNull());
  }

 private:
  QTemporaryDir folder_{QCoreApplication::applicationDirPath() + "/viewer-XXXXXX"};
  const QString path_ = folder_.filePath("large landscape.png");
};

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  TaskImageWindowTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "tasks_image_window_gui_test.moc"
