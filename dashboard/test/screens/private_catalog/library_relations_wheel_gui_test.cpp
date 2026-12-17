// Regression test for Qt QComboBox wheel-stealing in scrolling forms (LibraryRelations /
// LibraryEditor). Wheel events are sent through the window system via QTest::wheelEvent
// so ignored events propagate to the parent QScrollArea just as in a real session.

#include "screens/private_catalog/library_editor.hpp"
#include "screens/private_catalog/library_relations.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QComboBox>
#include <QFormLayout>
#include <QJsonArray>
#include <QJsonObject>
#include <QScrollArea>
#include <QScrollBar>
#include <QTest>
#include <QWidget>
#include <QWindow>

namespace {

using namespace rp::dashboard::private_catalog;

QJsonObject relation(const QString& type, const QString& direction = {}) {
  return {{"relation", type}, {"direction", direction}};
}

void wheel_over(QWidget* target, int notches) {
  QWidget* window = target->window();
  QVERIFY(window != nullptr);
  QVERIFY(window->windowHandle() != nullptr);
  const QPoint pos = target->mapTo(window, target->rect().center());
  QTest::wheelEvent(window->windowHandle(), pos, QPoint(0, 120 * notches));
  QApplication::processEvents();
}

void verify_choice_box_passes_wheel_to_scroll_area(QScrollArea* scroll, QComboBox* box) {
  QVERIFY(scroll != nullptr);
  QVERIFY(box != nullptr);
  QCOMPARE(box->focusPolicy(), Qt::StrongFocus);
  QVERIFY(box->count() >= 2);

  QScrollBar* bar = scroll->verticalScrollBar();
  QVERIFY(bar->maximum() > 0);

  // Unfocused: wheel down must scroll the parent QScrollArea and leave currentIndex() untouched.
  scroll->setFocus();
  scroll->ensureWidgetVisible(box);
  bar->setValue(qMin(bar->value(), bar->maximum() - 1));
  QApplication::processEvents();
  QVERIFY(!box->hasFocus());

  const int initial_index = box->currentIndex();
  const int start_scroll = bar->value();
  wheel_over(box, -1);
  QCOMPARE(box->currentIndex(), initial_index);
  QVERIFY2(bar->value() > start_scroll,
           "Expected parent QScrollArea to scroll down when wheeling over unfocused ChoiceBox");

  // Focused: ChoiceBox unconditionally ignores wheel events so a just-edited combo never
  // changes under a subsequent page scroll.
  scroll->ensureWidgetVisible(box);
  box->setFocus();
  QApplication::processEvents();
  QVERIFY(box->hasFocus());

  const int before_focused = bar->value();
  if (before_focused > 0) {
    wheel_over(box, 1);
    QCOMPARE(box->currentIndex(), initial_index);
    QVERIFY2(bar->value() < before_focused,
             "Expected parent QScrollArea to scroll up when wheeling over focused ChoiceBox");
  } else {
    wheel_over(box, -1);
    QCOMPARE(box->currentIndex(), initial_index);
    QVERIFY2(bar->value() > before_focused,
             "Expected parent QScrollArea to scroll down when wheeling over focused ChoiceBox");
  }
}

}  // namespace

class LibraryRelationsWheelGuiTest : public QObject {
  Q_OBJECT

 private slots:
  // Baseline control: proves QTest::wheelEvent genuinely triggers Qt's default QComboBox
  // wheel-steal behaviour when no wheel guard is installed.
  void plainComboBoxStealsWheelWithoutGuard() {
    QScrollArea scroll;
    scroll.setWidgetResizable(true);
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    auto* plain = new QComboBox(page);
    plain->addItems({"First", "Second", "Third"});
    form->addRow("Plain", plain);
    auto* other = new QWidget(page);
    other->setFocusPolicy(Qt::StrongFocus);
    other->setMinimumHeight(1500);
    form->addRow(other);
    scroll.setWidget(page);
    scroll.resize(520, 400);
    scroll.show();
    QVERIFY(QTest::qWaitForWindowExposed(&scroll));
    other->setFocus();
    QApplication::processEvents();

    QScrollBar* bar = scroll.verticalScrollBar();
    QVERIFY(bar->maximum() > 0);
    QCOMPARE(bar->value(), 0);
    QCOMPARE(plain->currentIndex(), 0);
    QVERIFY(!plain->hasFocus());

    wheel_over(plain, -1);
    QVERIFY2(plain->currentIndex() != 0,
             "Control check failed: plain QComboBox did not steal the wheel event");
    QCOMPARE(bar->value(), 0);
  }

  // Direct LibraryRelations-in-QScrollArea probe: wheeling over role or link-type combos
  // (unfocused or focused) must scroll the QScrollArea and leave drafts/dirty clean.
  void libraryRelationsScrollsParentWithoutChangingValue() {
    QScrollArea scroll;
    scroll.setWidgetResizable(true);
    auto* page = new QWidget;
    auto* form = new QFormLayout(page);
    QObject owner;
    auto* relations = new LibraryRelations(page, &owner);
    relations->addRoleRow(form);
    relations->addLinkRows(form);
    auto* filler = new QWidget(page);
    filler->setMinimumHeight(1500);
    form->addRow(filler);
    scroll.setWidget(page);

    const QJsonObject subject{
        {"kind", "character"},
        {"id", "character:fixture-a"},
        {"name", "Fixture Character"},
        {"role", ""},
        {"entity_links", QJsonArray{"character:fixture-b"}},
        {"entity_relations", QJsonObject{{"character:fixture-b", relation("related")}}},
        {"relation_history", QJsonArray{}},
    };
    const QJsonObject peer{
        {"kind", "character"},
        {"id", "character:fixture-b"},
        {"name", "Fixture Peer"},
        {"role", ""},
        {"entity_relations", QJsonObject{}},
    };
    relations->load(subject, QJsonArray{subject, peer});
    relations->setPeers(subject["entity_links"].toArray());

    scroll.resize(520, 400);
    scroll.show();
    QVERIFY(QTest::qWaitForWindowExposed(&scroll));
    QApplication::processEvents();

    auto* role = page->findChild<QComboBox*>("libraryRole");
    auto* link = page->findChild<QComboBox*>("libraryRelationType");
    QVERIFY(role != nullptr);
    QVERIFY(link != nullptr);

    verify_choice_box_passes_wheel_to_scroll_area(&scroll, role);
    verify_choice_box_passes_wheel_to_scroll_area(&scroll, link);

    QVERIFY(!relations->dirty());
    QJsonObject saved;
    relations->addTo(saved, false);
    QVERIFY(saved.isEmpty());
  }

  // Real LibraryEditor widget: verifies the editor's own QScrollArea scrolls past role and
  // link-type combos without marking the editor dirty.
  void libraryEditorScrollsPastRoleAndLinkTypeCombos() {
    LibraryEditor editor("character", nullptr);
    const QJsonObject subject{
        {"kind", "character"},
        {"id", "character:fixture-a"},
        {"name", "Fixture Character"},
        {"role", "boss"},
        {"entity_links", QJsonArray{"character:fixture-b"}},
        {"entity_relations", QJsonObject{{"character:fixture-b", relation("related")}}},
        {"relation_history", QJsonArray{}},
    };
    const QJsonObject peer{
        {"kind", "character"},
        {"id", "character:fixture-b"},
        {"name", "Fixture Peer"},
        {"role", ""},
        {"entity_relations", QJsonObject{}},
    };
    editor.setEntry(subject, QJsonArray{subject, peer}, {});
    editor.resize(520, 400);
    editor.show();
    QVERIFY(QTest::qWaitForWindowExposed(&editor));
    QApplication::processEvents();

    auto* scroll = editor.findChild<QScrollArea*>();
    auto* role = editor.findChild<QComboBox*>("libraryRole");
    auto* link = editor.findChild<QComboBox*>("libraryRelationType");
    QVERIFY(scroll != nullptr);
    QVERIFY(role != nullptr);
    QVERIFY(link != nullptr);

    verify_choice_box_passes_wheel_to_scroll_area(scroll, role);
    verify_choice_box_passes_wheel_to_scroll_area(scroll, link);
    QVERIFY(!editor.dirty());
  }
};

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  LibraryRelationsWheelGuiTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "library_relations_wheel_gui_test.moc"
