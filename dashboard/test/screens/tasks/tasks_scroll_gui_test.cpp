// Exercise the real PATCH -> GET -> card rebuild, including keyboard focus
// on a button that is disappearing and replies arriving after a user scroll.
#include <QApplication>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QScrollBar>
#include <QtTest>

#include "screens/ca_tasks/fake_control.hpp"
#include "screens/tasks/tasks_screen.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::tasks;

namespace {

QByteArray queueJson(const QString& status, bool read = false) {
  QJsonArray rows;
  for (int i = 0; i < 48; ++i) {
    QJsonObject row{{"id", QString::number(i)}, {"title", QString("Task %1").arg(i)},
                    {"status", i == 24 ? status : QString("pending")}};
    if (i == 24 && read) row.insert("read_at", "today");
    rows.append(row);
  }
  return QJsonDocument(QJsonObject{{"tasks", rows}, {"unread", read ? 47 : 48}}).toJson();
}

QWidget* card(TasksWidget& tasks, int index) {
  const auto title = QString("<b>Task %1</b>").arg(index);
  for (auto* label : tasks.findChildren<QLabel*>()) {
    if (label->text() == title && label->isVisible()) return label->parentWidget();
  }
  return nullptr;
}

QPushButton* button(QWidget* parent, const QString& text) {
  for (auto* b : parent->findChildren<QPushButton*>()) {
    if (b->text() == text && b->isVisible()) return b;
  }
  return nullptr;
}

void populate(TasksWidget& tasks, const QString& status) {
  TaskList list;
  parse_task_list_json(queueJson(status).toStdString(), list);
  tasks.reset_filters();
  tasks.resize(1030, 770);
  tasks.set_task_list(list);
  tasks.show();
  QApplication::processEvents();
}

}  // namespace

class ScrollTest : public QObject {
  Q_OBJECT

 private slots:
  void action_data() {
    QTest::addColumn<QString>("action");
    QTest::addColumn<QString>("before");
    QTest::addColumn<QString>("after");
    QTest::addColumn<QString>("filter");
    QTest::newRow("start") << "Start" << "pending" << "in_progress" << "all";
    QTest::newRow("done") << "Done" << "pending" << "done" << "all";
    QTest::newRow("reject") << "Reject" << "pending" << "rejected" << "all";
    QTest::newRow("filtered") << "Start" << "pending" << "in_progress" << "pending";
    QTest::newRow("unread") << "Mark read" << "pending" << "pending" << "unread";
    QTest::newRow("read") << "Mark read" << "pending" << "pending" << "all";
    QTest::newRow("reopen-last") << "Reopen" << "done" << "pending" << "all";
  }

  void action() {
    QFETCH(QString, action);
    QFETCH(QString, before);
    QFETCH(QString, after);
    QFETCH(QString, filter);
    rp::dashboard::test::FakeControl control;
    TasksWidget tasks;
    tasks.set_api_client(control.make_client(&tasks));
    populate(tasks, before);
    tasks.set_filters_and_sort(filter == "unread" ? "all" : filter, filter == "unread",
                               "", "newest");
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
    control.reply("PATCH /tasks/24", 200, "{}");
    control.reply("GET /tasks", 200, queueJson(after, action == "Mark read"));
    QSignalSpy loaded(&tasks, &TasksWidget::tasks_loaded);
    auto* area = tasks.findChild<QScrollArea*>();
    auto* bar = area->verticalScrollBar();
    auto* target = card(tasks, 24);
    QVERIFY(target);
    auto* hit = button(target, action);
    QVERIFY(hit);
    bar->setValue(target->mapTo(area->widget(), QPoint()).y() - 70);
    hit->setFocus();
    const int place = bar->value();
    QVERIFY(place > 1500);
    QTest::mouseClick(hit, Qt::LeftButton);
    if (action == "Mark read") {
      // A read receipt updates the card in place. It does not fetch the queue again.
      QTRY_VERIFY(!tasks.task_list().tasks.at(24).is_unread());
    } else {
      QTRY_COMPARE(loaded.size(), 1);
    }
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QApplication::processEvents();
    QCOMPARE(control.count("PATCH", "/tasks/24"), 1);
    QCOMPARE(control.count("GET", "/tasks"), action == "Mark read" ? 0 : 1);
    if (action == "Reopen") {
      // The final group emptied. Stay near the end, not the new pending row.
      QVERIFY(bar->value() >= bar->maximum() - 200);
    } else {
      QVERIFY2(qAbs(bar->value() - place) < 10, qPrintable(QString("place %1 became %2")
                                                        .arg(place).arg(bar->value())));
    }
    if (filter != "all") QVERIFY(!card(tasks, 24));
  }

  void lateReplyAndNewCard() {
    rp::dashboard::test::FakeControl control;
    TasksWidget tasks;
    tasks.set_api_client(control.make_client(&tasks));
    populate(tasks, "pending");
    auto* area = tasks.findChild<QScrollArea*>();
    auto* bar = area->verticalScrollBar();
    bar->setValue(1200);
    auto rows = QJsonDocument::fromJson(queueJson("pending")).object().value("tasks").toArray();
    rows.prepend(QJsonObject{{"id", "new"}, {"title", "New item"}, {"status", "pending"}});
    control.reply("GET /tasks", 200, QJsonDocument(QJsonObject{{"tasks", rows}}).toJson());
    control.delay("GET /tasks", 50);
    QSignalSpy loaded(&tasks, &TasksWidget::tasks_loaded);
    tasks.reload();
    auto* target = card(tasks, 32);
    QVERIFY(target);
    bar->setValue(target->mapTo(area->widget(), QPoint()).y() + 29);
    QTRY_COMPARE(loaded.size(), 1);
    QTRY_VERIFY(card(tasks, 32));
    QTRY_COMPARE(card(tasks, 32)->mapTo(area->viewport(), QPoint()).y(), -29);
    bar->setValue(2000);
    QApplication::processEvents();
    QCOMPARE(bar->value(), 2000);
  }

  void tallReviewAndExplicitFilters() {
    TasksWidget tasks;
    tasks.image_loader()->set_decoder([](const QString&, const QSize&) {
      QImage image(32, 32, QImage::Format_RGB32);
      image.fill(Qt::blue);
      return image;
    });
    populate(tasks, "pending");
    auto list = tasks.task_list();
    for (int i = 0; i < 32; ++i) {
      list.tasks[24].attachments.push_back({"plate.png", "drawing.png", 0});
    }
    tasks.set_task_list(list);
    auto* area = tasks.findChild<QScrollArea*>();
    auto* bar = area->verticalScrollBar();
    auto* target = card(tasks, 24);
    QVERIFY(target);
    auto* more = target->findChild<QPushButton*>("taskMoreImages");
    QVERIFY(more);
    for (int i = 0; i < 3; ++i) more->click();
    QTRY_VERIFY(target->height() > 1250);
    bar->setValue(target->mapTo(area->widget(), QPoint()).y() + 830);
    tasks.set_task_list(list);
    QTRY_VERIFY(card(tasks, 24)->height() > 1250);
    QTRY_COMPARE(card(tasks, 24)->mapTo(area->viewport(), QPoint()).y(), -830);
    // Moving that entire board should not skip the following six cards.
    list.tasks[24].status = TaskStatus::Done;
    tasks.set_task_list(list);
    QTRY_COMPARE(card(tasks, 25)->mapTo(area->viewport(), QPoint()).y(), 0);
    tasks.set_filters_and_sort("pending", false, "", "oldest");
    QApplication::processEvents();
    QCOMPARE(bar->value(), 0);
  }

  void nextSurvivorAcrossGroups() {
    TasksWidget tasks;
    populate(tasks, "pending");
    auto list = tasks.task_list();
    list.tasks[24].description = std::string(100, '\n') + "End of review";
    for (size_t i = 25; i < list.tasks.size(); ++i) list.tasks[i].status = TaskStatus::InProgress;
    tasks.set_task_list(list);
    auto* area = tasks.findChild<QScrollArea*>();
    auto* bar = area->verticalScrollBar();
    QTRY_VERIFY(card(tasks, 24)->height() > 900);
    bar->setValue(card(tasks, 24)->mapTo(area->widget(), QPoint()).y() + 810);
    list.tasks[24].status = TaskStatus::Done;
    list.tasks[25].status = TaskStatus::Done;
    tasks.set_task_list(list);
    QTRY_COMPARE(card(tasks, 26)->mapTo(area->viewport(), QPoint()).y(), 0);
  }

  void temporaryImageClamp() {
    TasksWidget tasks;
    tasks.image_loader()->set_decoder([](const QString&, const QSize&) {
      QThread::msleep(65);
      QImage image(514, 1560, QImage::Format_RGB32);
      image.fill(Qt::blue);
      return image;
    });
    populate(tasks, "pending");
    auto list = tasks.task_list();
    list.tasks.resize(1);
    list.tasks[0].doc = NoteDoc{"![First](page1.png)", {}};
    tasks.set_task_list(list);
    tasks.set_open_task_id("0");
    auto* area = tasks.findChild<QScrollArea*>();
    auto* bar = area->verticalScrollBar();
    // The old 48-card range can still be present until the next layout pass.
    QTRY_VERIFY(card(tasks, 0)->height() > 1300);
    QTRY_COMPARE(tasks.image_loader()->pending(), 0);
    QTRY_VERIFY(bar->maximum() > 850);
    bar->setValue(820);
    // The incoming image is still decoding and its placeholder is one line tall.
    list.tasks[0].doc = NoteDoc{"![Second](page2.png)", {}};
    tasks.set_task_list(list);
    QTRY_VERIFY(bar->maximum() < 820);
    QTRY_VERIFY(bar->maximum() > 850);
    QTRY_COMPARE(bar->value(), 820);
  }

  void refreshRepliesOutOfOrder() {
    rp::dashboard::test::FakeControl control;
    TasksWidget tasks;
    tasks.set_api_client(control.make_client(&tasks));
    populate(tasks, "pending");
    control.reply("GET /tasks", 200, queueJson("pending"));
    control.delay("GET /tasks", 250);
    QSignalSpy loaded(&tasks, &TasksWidget::tasks_loaded);
    tasks.reload();
    QTRY_COMPARE(control.count("GET", "/tasks"), 1);
    control.reply("GET /tasks", 200, queueJson("done"));
    control.delay("GET /tasks", 0);
    tasks.reload();
    QTRY_COMPARE(loaded.size(), 1);
    QVERIFY(tasks.task_list().tasks.at(24).status == TaskStatus::Done);
    QVERIFY(!loaded.wait(350));
    QVERIFY(tasks.task_list().tasks.at(24).status == TaskStatus::Done);
  }

  void noteToggleAndDelayedImage() {
    TasksWidget tasks;
    tasks.image_loader()->set_decoder([](const QString&, const QSize&) {
      QThread::msleep(40);
      QImage image(580, 820, QImage::Format_RGB32);
      image.fill(Qt::blue);
      return image;
    });
    populate(tasks, "pending");
    auto list = tasks.task_list();
    list.tasks[12].doc = NoteDoc{"![North](floor plan.png)", {}};
    list.tasks[12].read_at = "today";
    tasks.set_task_list(list);
    auto* area = tasks.findChild<QScrollArea*>();
    auto* bar = area->verticalScrollBar();
    QApplication::processEvents();
    auto* target = card(tasks, 12);
    QVERIFY(target);
    bar->setValue(target->mapTo(area->widget(), QPoint()).y() - 55);
    auto* read = button(target, "Read note and answer");
    QVERIFY(read);
    QTest::mouseClick(read, Qt::LeftButton);
    QTRY_VERIFY(tasks.open_note_reader("12"));
    QTRY_COMPARE(card(tasks, 12)->mapTo(area->viewport(), QPoint()).y(), 55);
    auto* other = card(tasks, 30);
    QVERIFY(other);
    bar->setValue(other->mapTo(area->widget(), QPoint()).y() + 23);
    tasks.set_task_list(list);
    QTRY_VERIFY(tasks.image_loader()->pending() == 0);
    QTRY_COMPARE(card(tasks, 30)->mapTo(area->viewport(), QPoint()).y(), -23);
  }

  void noteAndMoreImagesKeepTheCards() {
    TasksWidget tasks;
    tasks.image_loader()->set_decoder([](const QString&, const QSize&) {
      QImage image(32, 32, QImage::Format_RGB32);
      image.fill(Qt::blue);
      return image;
    });
    populate(tasks, "pending");
    auto list = tasks.task_list();
    list.tasks[18].read_at = "today";
    list.tasks[18].doc = NoteDoc{"A short note.", {}};
    for (int i = 0; i < 20; ++i) {
      list.tasks[18].attachments.push_back({"plate.png", "drawing.png", 0});
    }
    tasks.set_task_list(list);
    QApplication::processEvents();
    auto* area = tasks.findChild<QScrollArea*>();
    auto* bar = area->verticalScrollBar();
    auto* target = card(tasks, 18);
    QVERIFY(target);
    bar->setValue(target->mapTo(area->widget(), QPoint()).y() - 40);
    const int place = bar->value();
    QVERIFY(place > 200);

    auto* more = target->findChild<QPushButton*>("taskMoreImages");
    QVERIFY(more);
    more->click();
    QApplication::processEvents();
    QCOMPARE(card(tasks, 18), target);
    QVERIFY2(qAbs(bar->value() - place) < 8,
             qPrintable(QString("show more moved %1 to %2").arg(place).arg(bar->value())));

    auto* read = button(target, "Read note and answer");
    QVERIFY(read);
    read->click();
    QApplication::processEvents();
    QCOMPARE(card(tasks, 18), target);
    QVERIFY(tasks.open_note_reader("18"));
    QVERIFY2(qAbs(bar->value() - place) < 8,
             qPrintable(QString("open note moved %1 to %2").arg(place).arg(bar->value())));

    auto* hide = button(target, "Hide note");
    QVERIFY(hide);
    hide->click();
    QApplication::processEvents();
    QCOMPARE(card(tasks, 18), target);
    QVERIFY(!tasks.open_note_reader("18"));
    QVERIFY2(qAbs(bar->value() - place) < 8,
             qPrintable(QString("hide note moved %1 to %2").arg(place).arg(bar->value())));
  }
};

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  ScrollTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "tasks_scroll_gui_test.moc"
