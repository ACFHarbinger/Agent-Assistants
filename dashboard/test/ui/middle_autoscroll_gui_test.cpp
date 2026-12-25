#include <QApplication>
#include <QLabel>
#include <QScrollArea>
#include <QScrollBar>
#include <QtTest>

#include "support/isolated_settings.hpp"
#include "ui/frame/middle_autoscroll.hpp"

class MiddleAutoscrollTest : public QObject {
  Q_OBJECT

 private slots:
  void middleDragScrollsAndASecondClickStops() {
    QScrollArea area;
    auto* body = new QLabel;
    body->setFixedSize(400, 2400);
    area.setWidget(body);
    area.resize(320, 240);
    area.show();
    QVERIFY(QTest::qWaitForWindowExposed(&area));
    auto* bar = area.verticalScrollBar();
    QVERIFY(bar->maximum() > 200);
    bar->setValue(0);

    const QPoint origin = area.viewport()->rect().center();
    QTest::mousePress(area.viewport(), Qt::MiddleButton, Qt::NoModifier, origin);
    QTest::mouseMove(area.viewport(), origin + QPoint(0, 80));
    QTRY_VERIFY(bar->value() > 0);
    const int moved = bar->value();
    QTest::mouseClick(area.viewport(), Qt::MiddleButton, Qt::NoModifier, origin);
    QTest::qWait(40);
    QCOMPARE(bar->value(), moved);
  }
};

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  rp::dashboard::common::install_middle_autoscroll(app);
  MiddleAutoscrollTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "middle_autoscroll_gui_test.moc"
