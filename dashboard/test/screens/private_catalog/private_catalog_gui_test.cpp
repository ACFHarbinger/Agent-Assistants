#include "../ca_tasks/fake_control.hpp"
#include "screens/private_catalog/game_library.hpp"
#include "screens/private_catalog/library_associations.hpp"
#include "screens/private_catalog/library_editor.hpp"
#include "screens/private_catalog/library_grid.hpp"
#include "screens/private_catalog/library_viewer.hpp"
#include "screens/private_catalog/library_page.hpp"
#include "screens/private_catalog/private_catalog_discovery.hpp"
#include "screens/private_catalog/private_catalog_screen.hpp"
#include "screens/private_catalog/private_catalog_workspace.hpp"

#include "support/density_round.hpp"
#include "support/hold_jobs.hpp"
#include <QBuffer>
#include <QContextMenuEvent>
#include <QMenu>
#include <QCheckBox>
#include <QComboBox>
#include <QImage>
#include <QInputDialog>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QMessageBox>
#include <QPlainTextEdit>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QProcess>
#include <QPushButton>
#include <QSignalSpy>
#include <QSpinBox>
#include <QScrollArea>
#include <QScrollBar>
#include <QStandardPaths>
#include <QTableWidget>
#include <QTabWidget>
#include <QTreeWidget>
#include <QRegularExpression>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTemporaryFile>
#include <QWheelEvent>
#include <QtTest>

#include <algorithm>
#include <utility>

using namespace rp::dashboard;
using private_catalog::PrivateCatalogWidget;

namespace {
const QByteArray base = "/private/provenance/";
const QByteArray grant = R"({"mode":"synthetic","lease":"fixture-lease"})";
const QByteArray rows = R"({"counts":{"cards":1,"decisions":0,"distinctions":0},
  "cards":[{"asset_id":"card-1","form_id":"form-1","label":"Fixture card"}],
  "refs":[{"ref_id":"ref-1","label":"Private fixture"}],"ref_id":"ref-1","label":"Private fixture",
  "note":"Private note","donors":{},"reviews":{},"distinctions":{},"rows":[]})";

struct Fixture {
  test::FakeControl origin;
  ApiClient api{{validate_control_url("http://127.0.0.1:" + std::to_string(origin.port())).url,
                 {}}};
  PrivateCatalogWidget panel;

  Fixture() {
    qputenv("RP_CATALOG_SESSION_ORIGIN", QByteArray::fromStdString(api.base_url().origin));
    qputenv("RP_CATALOG_SESSION_TOKEN", "fixture-launch-token");
    reply("unlock", grant);
    reply("query", rows);
    reply("lock", "{}");
    reply("watch", "{}");
    delay("watch", 30000);
    delay("preview", 500);
    origin.reply("POST " + base + "preview", 200, "late preview");
    panel.set_api(&api);
  }

  ~Fixture() {
    qunsetenv("RP_CATALOG_SESSION_ORIGIN");
    qunsetenv("RP_CATALOG_SESSION_TOKEN");
  }

  void reply(const QByteArray& route, const QByteArray& body) {
    origin.reply("POST " + base + route, 200, body);
  }
  void delay(const QByteArray& route, int ms) { origin.delay("POST " + base + route, ms); }
  int calls(const QByteArray& route) const { return origin.count("POST", base + route); }
  // The catalog opens by itself when its screen is shown; there is no unlock button.
  void unlock() {
    panel.show();
    panel.consider_auto_unlock();
  }
  QWidget* session() { return panel.findChild<QWidget*>("catalogSession"); }
};

QJsonObject relation(const QString& type, const QString& direction = {}) {
  return {{"relation", type}, {"direction", direction}};
}

QJsonObject character(const QString& id, const QString& name, const QJsonArray& refs,
                      const QJsonObject& relations = {}, const QString& role = {}) {
  return {{"kind", "character"}, {"id", id}, {"name", name}, {"type", "character"},
          {"status", "Concept"}, {"refs", refs},
          {"entity_links", QJsonArray::fromStringList(relations.keys())},
          {"entity_relations", relations}, {"role", role}, {"relation_history", QJsonArray{}}};
}

QComboBox* relationCombo(QWidget& editor, const QString& peer) {
  for (auto* box : editor.findChildren<QComboBox*>("libraryRelationType"))
    if (box->property("peer").toString() == peer) return box;
  return nullptr;
}

void pick(QComboBox* box, const QString& text) {
  const int index = box->findText(text);
  QVERIFY2(index >= 0, qPrintable(text));
  box->setCurrentIndex(index);
}

// What a picker lists: each row's id and whether it is checked. Closes the picker again.
QStringList pickerRows(QWidget* editor, const char* opener) {
  editor->findChild<QPushButton*>(opener)->click();
  auto* dialog = editor->findChild<QDialog*>("libraryPicker");
  QStringList out;
  if (!dialog) return out;
  auto* choices = dialog->findChild<QListWidget*>("libraryChoices");
  for (int i = 0; i < choices->count(); ++i)
    out << choices->item(i)->data(Qt::UserRole).toString() + ':' +
               QString::number(int(choices->item(i)->checkState()));
  delete dialog;
  return out;
}

QPushButton* referencesButton(QWidget* grid, const QString& id) {
  for (auto* button : grid->findChildren<QPushButton*>("libraryReferences"))
    if (button->property("id").toString() == id) return button;
  return nullptr;
}

// Echo the pilot handshake on demand. No real catalog or user data is used.
class PilotPanel final : public PrivateCatalogWidget {
 public:
  mutable QPointer<QProcess> pilot;

 protected:
  QProcess* make_catalog_server() const override {
    pilot = new QProcess(qApp);
    pilot->setProgram(QStandardPaths::findExecutable("cat"));
    return pilot;
  }
};
}  // namespace

class PrivateCatalogTest : public QObject {
  Q_OBJECT

 private slots:
  void onlySourcesInheritAndUnlinkPreservesSharedRefs() {
    const private_catalog::LibraryAssociations index(QJsonArray{
        QJsonObject{{"kind","character"},{"id","a"},{"refs",QJsonArray{"one","shared"}}},
        QJsonObject{{"kind","character"},{"id","b"},{"refs",QJsonArray{"two","shared"}}},
        QJsonObject{{"kind","source"},{"id","s"},{"refs",QJsonArray{"own"}}}});
    const QJsonArray direct{"own", "two"};
    QCOMPARE(index.refIds("source", direct, {"a", "b", "missing"}), (QSet<QString>{"own", "one", "two", "shared"}));
    QCOMPARE(index.refIds("source", direct, {"b"}), (QSet<QString>{"own", "two", "shared"}));
    QCOMPARE(index.refIds("source", direct, {}), (QSet<QString>{"own", "two"}));
    QCOMPARE(index.refIds("character", {"one", "shared"}, {"s"}), (QSet<QString>{"one", "shared"}));
    const private_catalog::LibraryAssociations refreshed(QJsonArray{
        QJsonObject{{"kind", "character"}, {"id", "a"}, {"refs", QJsonArray{"shared"}}}});
    QCOMPARE(refreshed.refIds("source", direct, {"a"}), (QSet<QString>{"own", "two", "shared"}));
  }

  void sourceGalleryIncludesBothTiersButSavesOnlyDirectRefs() {
    QJsonArray ids, refs;
    for (int i = 0; i < 43; ++i) {
      const auto id = QString("ref-%1").arg(i);
      ids.append(id);
      refs.append(QJsonObject{{"ref_id", id}, {"label", id}, {"tier", i < 34 ? "T1" : "T2"}});
    }
    refs.append(QJsonObject{{"ref_id", "series-only"}, {"label", "Series only"}});
    const QJsonArray direct{"ref-0", "series-only"};
    const QJsonObject series{{"kind","source"},{"id","s"},{"name","Series"},
                             {"refs",direct},{"links",QJsonArray{"a"}}};
    const QJsonObject actor{{"kind","character"},{"id","a"},{"name","Actor"},
                            {"refs",ids},{"links",QJsonArray{"s"}}};
    private_catalog::LibraryPage page([](auto, auto, auto) {}, new QWidget, false, nullptr);
    QJsonObject saved;
    page.write = [&](const QJsonObject& body) { saved = body["listing"].toObject(); };
    page.populate({series, actor}, refs, {});
    page.show();
    auto* editor = page.findChild<QWidget*>("sourceEditor");
    auto* grid = page.findChild<QWidget*>("sourceGrid");
    auto* gallery = page.findChild<QWidget*>("galleryGrid");
    QVERIFY(editor && grid && gallery);
    editor->findChild<QPushButton*>("librarySave")->click();
    QCOMPARE(saved["refs"].toArray(), direct);
    QTRY_VERIFY(grid->findChild<QPushButton*>("libraryReferences"));
    auto* button = grid->findChild<QPushButton*>("libraryReferences");
    QCOMPARE(button->text(), "References (44)");
    button->click();
    QVERIFY(gallery->isVisible());
    QVERIFY(gallery->findChild<QLabel*>("libraryStats")->text().startsWith("44 images total"));
  }

  void basedOnToggleKeepsSavedRefsAndBothPickersDirect() {
    const QJsonArray refs{QJsonObject{{"ref_id", "own"}, {"label", "Own"}},
                          QJsonObject{{"ref_id", "borrowed"}, {"label", "Borrowed"}},
                          QJsonObject{{"ref_id", "series"}, {"label", "Series"}}};
    auto game = character("game", "Game Fixture", {"own"}, {{"origin", relation("based_on", "out")}});
    game.insert("links", QJsonArray{"s"});
    const auto origin = character("origin", "Origin Fixture", {"borrowed"},
                                  {{"game", relation("based_on", "in")}});
    const QJsonObject series{{"kind", "source"}, {"id", "s"}, {"name", "Series Fixture"},
                             {"refs", QJsonArray{"series"}}, {"links", QJsonArray{"origin"}}};
    private_catalog::LibraryPage page([](auto, auto, auto) {}, new QWidget, false, nullptr);
    QList<QJsonObject> saves;
    page.write = [&](const QJsonObject& body) { saves.append(body["listing"].toObject()); };
    page.populate({game, origin, series}, refs, {});
    page.resize(1600, 900);
    page.show();
    auto* tabs = page.findChild<QTabWidget*>("libraryTabs");
    for (int tab = 0; tab < 2; ++tab) {
      const QString kind = tab ? "character" : "source";
      tabs->setCurrentIndex(tab);
      auto* editor = page.findChild<QWidget*>(kind + "Editor");
      auto* grid = page.findChild<QWidget*>(kind + "Grid");
      auto* toggle = grid->findChild<QCheckBox*>("libraryBasedOnImages");
      QVERIFY(toggle);
      QCOMPARE(toggle->text(), "Include \"Based on\" images");
      QVERIFY(!toggle->isChecked());
      const QString id = tab ? "game" : "s";
      QTRY_VERIFY(referencesButton(grid, id));
      QCOMPARE(referencesButton(grid, id)->text(), "References (" + QString::number(tab ? 1 : 2) + ")");
      editor->findChild<QPushButton*>("librarySave")->click();
      const auto off = saves.takeLast();
      const auto references = pickerRows(editor, "libraryImages");
      const auto covers = pickerRows(editor, "libraryCover");
      QCOMPARE(references.size(), 3);
      QVERIFY(!covers.isEmpty());

      // Unsaved text must survive: the toggle only rebuilds the cards.
      auto* notes = editor->findChild<QPlainTextEdit*>("libraryNotes");
      notes->setPlainText("draft");
      toggle->click();
      QTRY_VERIFY(referencesButton(grid, id));
      QCOMPARE(referencesButton(grid, id)->text(), "References (" + QString::number(tab ? 2 : 3) + ")");
      QCOMPARE(notes->toPlainText(), "draft");
      notes->clear();
      editor->findChild<QPushButton*>("librarySave")->click();
      QCOMPARE(saves.takeLast(), off);
      QCOMPARE(off["refs"].toArray(), QJsonArray{tab ? "own" : "series"});
      QCOMPARE(pickerRows(editor, "libraryImages"), references);
      QCOMPARE(pickerRows(editor, "libraryCover"), covers);

      auto* other = page.findChild<QWidget*>(QString(tab ? "source" : "character") + "Grid")
                        ->findChild<QCheckBox*>("libraryBasedOnImages");
      QVERIFY(other->isChecked());
      other->click();
      QVERIFY(!toggle->isChecked());
      QTRY_VERIFY(referencesButton(grid, id));
      QCOMPARE(referencesButton(grid, id)->text(), "References (" + QString::number(tab ? 1 : 2) + ")");
    }
    QVERIFY(!page.findChild<QWidget*>("galleryGrid")->findChild<QCheckBox*>("libraryBasedOnImages"));
  }

  void basedOnCountsDriveTheImageSortAndTheGalleryNamesTheListing() {
    const QJsonArray refs{QJsonObject{{"ref_id", "own"}, {"label", "Own"}},
                          QJsonObject{{"ref_id", "one"}, {"label", "One"}},
                          QJsonObject{{"ref_id", "two"}, {"label", "Two"}},
                          QJsonObject{{"ref_id", "x"}, {"label", "X"}},
                          QJsonObject{{"ref_id", "y"}, {"label", "Y"}}};
    const auto game = character("game", "Aa Game", {"own"}, {{"origin", relation("based_on", "out")}});
    const auto origin = character("origin", "Origin Fixture", {"own", "one", "two"},
                                  {{"game", relation("based_on", "in")}});
    const auto lone = character("lone", "Lone Fixture", {"x", "y"});
    private_catalog::LibraryPage page([](auto, auto, auto) {}, new QWidget, false, nullptr);
    page.populate({game, origin, lone}, refs, {});
    page.resize(1600, 900);
    page.show();
    page.findChild<QTabWidget*>("libraryTabs")->setCurrentIndex(1);
    auto* grid = page.findChild<QWidget*>("characterGrid");
    auto* sort = grid->findChild<QComboBox*>("librarySort");
    sort->setCurrentIndex(sort->findData("refs"));
    const auto first = [grid]() -> QString {
      QPushButton* best = nullptr;
      for (auto* card : grid->findChildren<QPushButton*>("libraryCard"))
        if (!best || card->y() < best->y() || (card->y() == best->y() && card->x() < best->x())) best = card;
      return best ? best->property("id").toString() : QString{};
    };
    QTRY_COMPARE(first(), "game");  // 1, 3 and 2 direct images
    grid->findChild<QComboBox*>("libraryOrder")->setCurrentIndex(1);
    QTRY_COMPARE(first(), "origin");
    grid->findChild<QComboBox*>("libraryOrder")->setCurrentIndex(0);
    auto* toggle = grid->findChild<QCheckBox*>("libraryBasedOnImages");
    QVERIFY(toggle);
    toggle->click();
    QTRY_COMPARE(first(), "lone");  // game and origin now both count 3

    QTRY_VERIFY(referencesButton(grid, "game"));
    referencesButton(grid, "game")->click();
    auto* gallery = page.findChild<QWidget*>("galleryGrid");
    QVERIFY(gallery->isVisible());
    QTRY_COMPARE(gallery->findChildren<QPushButton*>("libraryThumbnail").size(), 3);
    QMap<QString, QString> via;
    for (auto* card : gallery->findChildren<QPushButton*>("libraryThumbnail")) {
      auto* label = card->findChild<QLabel*>("libraryVia");
      via.insert(card->property("id").toString(), label ? label->toolTip() : QString{});
    }
    // "own" is linked to both, so it is not there because of the toggle.
    QCOMPARE(via, (QMap<QString, QString>{{"own", ""}, {"one", "via Origin Fixture"},
                                          {"two", "via Origin Fixture"}}));
  }

  void basedOnInheritanceTruthTable() {
    // game is based on origin; origin is based on root. kin is related, alt is an alt outfit.
    const QJsonArray listings{
        character("game", "Game", {"g"}, {{"origin", relation("based_on", "out")},
                                          {"kin", relation("related")},
                                          {"alt", relation("alt_outfit_of", "in")}}),
        character("origin", "Origin", {"o"}, {{"game", relation("based_on", "in")},
                                              {"root", relation("based_on", "out")}}),
        character("root", "Root", {"r"}, {{"origin", relation("based_on", "in")}}),
        character("kin", "Kin", {"k"}, {{"game", relation("related")}}),
        character("alt", "Alt", {"a"}, {{"game", relation("alt_outfit_of", "out")}}),
        QJsonObject{{"kind", "source"}, {"id", "s"}, {"refs", QJsonArray{"series"}},
                    {"links", QJsonArray{"origin"}}}};
    const private_catalog::LibraryAssociations index(listings);
    using Ids = QSet<QString>;
    // based_on out, and nothing from related or alt_outfit_of; root is two hops away.
    QCOMPARE(index.refIds("character", {"g"}, {"s"}, "game", true), (Ids{"g", "o"}));
    // based_on in (game) and out (root).
    QCOMPARE(index.refIds("character", {"o"}, {"s"}, "origin", true), (Ids{"o", "g", "r"}));
    QCOMPARE(index.refIds("character", {"r"}, {}, "root", true), (Ids{"r", "o"}));
    QCOMPARE(index.refIds("character", {"k"}, {}, "kin", true), (Ids{"k"}));
    QCOMPARE(index.refIds("character", {"a"}, {}, "alt", true), (Ids{"a"}));
    // A source gains the characters based on its linked ones, but not what those are based on.
    QCOMPARE(index.refIds("source", {"series"}, {"origin"}, "s", true), (Ids{"series", "o", "g"}));
    QCOMPARE(index.refIds("source", {"series"}, {"root"}, "s", true), (Ids{"series", "r", "o"}));
    QCOMPARE(index.refIds("source", {"series"}, {"game"}, "s", true), (Ids{"series", "g"}));
    // The series' own images stay with the series.
    for (const QString id : {"game", "origin", "root", "kin", "alt"})
      QVERIFY(!index.refIds("character", {}, {"s"}, id, true).contains("series"));
    // Either row of a link is enough to know about it.
    const private_catalog::LibraryAssociations oneSided(QJsonArray{
        character("game", "Game", {"g"}, {{"origin", relation("based_on", "out")}}),
        QJsonObject{{"kind", "character"}, {"id", "origin"}, {"refs", QJsonArray{"o"}}}});
    QCOMPARE(oneSided.refIds("character", {"o"}, {}, "origin", true), (Ids{"o", "g"}));
    // Toggle off is what it always was.
    QCOMPARE(index.refIds("character", {"g"}, {"s"}, "game", false), (Ids{"g"}));
    QCOMPARE(index.refIds("character", {"g"}, {"s"}), (Ids{"g"}));
    QCOMPARE(index.refIds("source", {"series"}, {"origin"}, "s", false), (Ids{"series", "o"}));
    QCOMPARE(index.refIds("source", {"series"}, {"origin"}), (Ids{"series", "o"}));
    // Only the images the toggle adds are attributed.
    using Via = QHash<QString, QStringList>;
    QCOMPARE(index.via("character", {"o", "g"}, {}, "origin"), (Via{{"r", {"root"}}}));
    QCOMPARE(index.via("source", {"series"}, {"origin"}, "s"), (Via{{"g", {"game"}}}));
  }

  // Qt combos take the wheel without focus; scrolling the form must not retype a link.
  void scrollingOverRoleOrLinkTypeChangesNothing() {
    private_catalog::LibraryEditor editor("character", nullptr);
    const auto entry = character("hero", "Hero Fixture", {}, {{"one", relation("related")}}, "boss");
    editor.setEntry(entry, {entry, character("one", "Peer One", {})}, {});
    auto* role = editor.findChild<QComboBox*>("libraryRole");
    auto* one = relationCombo(editor, "one");
    QVERIFY(role && one);
    for (auto* box : {role, one}) {
      const int before = box->currentIndex();
      QWheelEvent wheel({5, 5}, {5, 5}, {}, {0, -120}, Qt::NoButton, Qt::NoModifier, Qt::NoScrollPhase, false);
      QApplication::sendEvent(box, &wheel);
      QCOMPARE(box->currentIndex(), before);
      QVERIFY(!wheel.isAccepted());  // left for the scroll area
    }
    QVERIFY(!editor.dirty());
  }

  void typeChangeAloneIsDirtyAndSendsOnlyThatLink() {
    private_catalog::LibraryEditor editor("character", nullptr);
    const auto entry = character("hero", "Hero Fixture", {}, {{"one", relation("related")},
                                                              {"two", relation("based_on", "in")}},
                                 "boss");
    const QJsonArray listings{entry, character("one", "Peer One", {}), character("two", "Peer Two", {}),
                              character("three", "Peer Three", {})};
    QList<QJsonObject> saves;
    editor.save = [&](QJsonObject row) { saves.append(row); };
    editor.setEntry(entry, listings, {});
    auto* save = editor.findChild<QPushButton*>("librarySave");
    auto* role = editor.findChild<QComboBox*>("libraryRole");
    auto* reason = editor.findChild<QLineEdit*>("libraryRelationReason");
    QVERIFY(role && reason);
    QCOMPARE(role->count(), 8);
    QCOMPARE(role->itemText(role->findData("event")), "Event");
    QCOMPARE(role->itemText(0), "Not set");
    QCOMPARE(role->currentData().toString(), "boss");
    QCOMPARE(editor.findChildren<QComboBox*>("libraryRelationType").size(), 2);
    auto* one = relationCombo(editor, "one");
    auto* two = relationCombo(editor, "two");
    QVERIFY(one && two);
    QStringList words;
    for (int i = 0; i < one->count(); ++i) words << one->itemText(i);
    QCOMPARE(words, (QStringList{"Related", "Based on Peer One", "Peer One is based on this",
                                 "Alt outfit of Peer One", "Peer One is an alt outfit of this"}));
    QCOMPARE(two->currentText(), "Peer Two is based on this");

    QVERIFY(!editor.dirty());
    save->click();
    for (const auto* key : {"role", "entity_relations", "relation_change", "relation_history"})
      QVERIFY2(!saves.last().contains(key), key);

    pick(one, "Based on Peer One");
    QVERIFY(editor.dirty());
    reason->setText("  same silhouette  ");
    editor.window()->setProperty("catalogOperator", "fixture-operator");
    save->click();
    auto expected = relation("based_on", "out");
    expected.insert("from", relation("related"));
    QCOMPARE(saves.last()["entity_relations"].toObject(), (QJsonObject{{"one", expected}}));
    QCOMPARE(saves.last()["relation_change"].toObject(),
             (QJsonObject{{"actor", "fixture-operator"}, {"reason", "same silhouette"}}));
    QVERIFY(!saves.last().contains("role"));

    const QList<QPair<QString, QJsonObject>> choices{
        {"Peer One is based on this", relation("based_on", "in")},
        {"Alt outfit of Peer One", relation("alt_outfit_of", "out")},
        {"Peer One is an alt outfit of this", relation("alt_outfit_of", "in")}};
    for (const auto& [text, value] : choices) {
      pick(one, text);
      save->click();
      auto sent = value;
      sent.insert("from", relation("related"));
      QCOMPARE(saves.last()["entity_relations"].toObject(), (QJsonObject{{"one", sent}}));
    }
    pick(one, "Related");
    QVERIFY(!editor.dirty());
    pick(two, "Related");
    save->click();
    auto back = relation("related");
    back.insert("from", relation("based_on", "in"));
    QCOMPARE(saves.last()["entity_relations"].toObject(), (QJsonObject{{"two", back}}));
    pick(two, "Peer Two is based on this");
    QVERIFY(!editor.dirty());

    role->setCurrentIndex(role->findData("elite"));
    QVERIFY(editor.dirty());
    save->click();
    QCOMPARE(saves.last()["role"].toString(), "elite");
    QVERIFY(!saves.last().contains("entity_relations"));
    QVERIFY(!saves.last().contains("relation_change"));
    role->setCurrentIndex(0);
    save->click();
    QVERIFY(saves.last().contains("role"));
    QCOMPARE(saves.last()["role"].toString(), "");
    role->setCurrentIndex(role->findData("boss"));
    QVERIFY(!editor.dirty());

    // A link added here has no stored type to name in "from".
    editor.findChild<QPushButton*>("libraryEntityLinks")->click();
    auto* list = editor.findChild<QListWidget*>("libraryChoices");
    QVERIFY(list);
    for (int i = 0; i < list->count(); ++i)
      if (list->item(i)->data(Qt::UserRole).toString() == "three") list->item(i)->setCheckState(Qt::Checked);
    editor.findChild<QDialog*>("libraryPicker")->accept();
    auto* three = relationCombo(editor, "three");
    QVERIFY(three);
    save->click();
    QVERIFY(!saves.last().contains("entity_relations"));
    QVERIFY(saves.last().contains("relation_change"));
    pick(three, "Alt outfit of Peer Three");
    save->click();
    QCOMPARE(saves.last()["entity_relations"].toObject(),
             (QJsonObject{{"three", relation("alt_outfit_of", "out")}}));
  }

  void relationHistoryNamesThePeers() {
    private_catalog::LibraryEditor editor("character", nullptr);
    auto entry = character("hero", "Hero Fixture", {}, {{"one", relation("based_on", "out")}});
    entry.insert("relation_history", QJsonArray{
        QJsonObject{{"changed_at", "2026-01-01"}, {"actor", "first"}, {"peer", "one"}, {"reason", ""},
                    {"previous", QJsonValue::Null}, {"current", relation("related")}},
        QJsonObject{{"changed_at", "2026-01-02"}, {"actor", "second"}, {"peer", "one"}, {"reason", "kit agreed"},
                    {"previous", relation("related")}, {"current", relation("based_on", "out")}}});
    editor.setEntry(entry, {entry, character("one", "Peer One", {})}, {});
    auto* history = editor.findChild<QPlainTextEdit*>("libraryRelationHistory");
    QVERIFY(history && history->isReadOnly());
    QCOMPARE(history->toPlainText(),
             QString::fromUtf8("2026-01-02 · second · Peer One · Related → Based on Peer One  kit agreed\n"
                               "2026-01-01 · first · Peer One · Not linked → Related"));
  }

  void refreshKeepsDraftTypeAndRoleAndAdoptsRemoteChanges() {
    private_catalog::LibraryEditor editor("character", nullptr);
    const auto one = character("one", "Peer One", {}), two = character("two", "Peer Two", {});
    const auto entry = character("hero", "Hero Fixture", {}, {{"one", relation("related")},
                                                              {"two", relation("related")}}, "boss");
    QJsonObject sent;
    editor.save = [&](QJsonObject row) { sent = row; };
    editor.setEntry(entry, {entry, one, two}, {});
    auto* role = editor.findChild<QComboBox*>("libraryRole");
    auto* save = editor.findChild<QPushButton*>("librarySave");
    QVERIFY(role && relationCombo(editor, "one") && relationCombo(editor, "two"));

    pick(relationCombo(editor, "one"), "Based on Peer One");
    // Remotely: both links retyped and the role changed. Only the first link has a draft here.
    auto remote = character("hero", "Hero Fixture", {}, {{"one", relation("alt_outfit_of", "in")},
                                                         {"two", relation("based_on", "in")}}, "elite");
    editor.refreshChoices({remote, one, two}, {});
    QCOMPARE(relationCombo(editor, "one")->currentText(), "Based on Peer One");
    QCOMPARE(relationCombo(editor, "two")->currentText(), "Peer Two is based on this");
    QCOMPARE(role->currentData().toString(), "elite");
    save->click();
    auto expected = relation("based_on", "out");
    // Still the type the edit started from, so the backend can refuse to overwrite the remote one.
    expected.insert("from", relation("related"));
    QCOMPARE(sent["entity_relations"].toObject(), (QJsonObject{{"one", expected}}));
    QVERIFY(!sent.contains("role"));

    role->setCurrentIndex(role->findData("mob"));
    remote.insert("role", "staff");
    editor.refreshChoices({remote, one, two}, {});
    QCOMPARE(role->currentData().toString(), "mob");
    save->click();
    QCOMPARE(sent["role"].toString(), "mob");

    // Unlinking drops the draft type; linking again starts from the stored one.
    const auto setLinked = [&](Qt::CheckState state) {
      editor.findChild<QPushButton*>("libraryEntityLinks")->click();
      auto* dialog = editor.findChild<QDialog*>("libraryPicker");
      auto* list = dialog->findChild<QListWidget*>("libraryChoices");
      for (int i = 0; i < list->count(); ++i)
        if (list->item(i)->data(Qt::UserRole).toString() == "one") list->item(i)->setCheckState(state);
      dialog->accept();
      delete dialog;
    };
    setLinked(Qt::Unchecked);
    QVERIFY(!relationCombo(editor, "one"));
    save->click();
    QVERIFY(!sent.contains("entity_relations"));
    QVERIFY(sent.contains("relation_change"));
    setLinked(Qt::Checked);
    QVERIFY(relationCombo(editor, "one"));
    QCOMPARE(relationCombo(editor, "one")->currentText(), "Peer One is an alt outfit of this");
    save->click();
    QVERIFY(!sent.contains("entity_relations"));
    QVERIFY(!sent.contains("relation_change"));

    // A link removed remotely takes its draft type with it.
    pick(relationCombo(editor, "two"), "Alt outfit of Peer Two");
    editor.refreshChoices({character("hero", "Hero Fixture", {}, {{"one", relation("alt_outfit_of", "in")}},
                                     "staff"), one, two}, {});
    QVERIFY(!relationCombo(editor, "two"));
    save->click();
    QVERIFY(!sent.contains("entity_relations"));
  }

  void roleFilterIncludesNoRoleAndIsCleared() {
    private_catalog::LibraryGrid grid("character", nullptr);
    auto older = character("older", "Older", {});
    older.remove("role");
    const QJsonArray all{character("a", "A", {}, {}, "boss"), character("b", "B", {}, {}, "event"),
                         character("c", "C", {}, {}, "boss"), character("d", "D", {}), older};
    grid.setRows(all);
    auto* filter = grid.findChild<QComboBox*>("libraryRoleFilter");
    auto* stats = grid.findChild<QLabel*>("libraryStats");
    QVERIFY(filter && stats);
    QStringList items;
    for (int i = 0; i < filter->count(); ++i) items << filter->itemText(i);
    QCOMPARE(items, (QStringList{"All Roles", "Staff", "Boss", "Elite", "Playable", "Mob", "Event", "Other", "No role"}));
    QVERIFY(stats->text().endsWith("showing 5"));
    pick(filter, "Boss");
    QVERIFY(stats->text().endsWith("showing 2"));
    pick(filter, "Event");
    QVERIFY(stats->text().endsWith("showing 1"));
    pick(filter, "Mob");
    QVERIFY(stats->text().endsWith("showing 0"));
    pick(filter, "No role");
    QVERIFY(stats->text().endsWith("showing 2"));
    grid.setRows(all);
    QCOMPARE(filter->currentText(), "No role");
    grid.clearFilters();
    QCOMPARE(filter->currentIndex(), 0);
    grid.setRows(all);
    QVERIFY(stats->text().endsWith("showing 5"));

    private_catalog::LibraryGrid sources("source", nullptr);
    QVERIFY(!sources.findChild<QComboBox*>("libraryRoleFilter"));
    sources.clearFilters();
  }

  // The tree keeps the height of each tag's row, which is measured again after a change of density.
  void tagRowsFollowTheDensity() {
    auto* editor = new private_catalog::LibraryEditor("character", nullptr);
    auto entry = character("hero", "Hero Fixture", {});
    entry.insert("tags", QJsonObject{{"Hair", QJsonArray{"silver", "long"}},
                                     {"Outfit", QJsonArray{"travel cloak with a very long clasp name", "boots"}},
                                     {"Personality", QJsonArray{"calm"}}});
    const auto fill = [&] { editor->setEntry(entry, {entry}, {}); };
    auto* tree = editor->findChild<QTreeWidget*>("libraryTags");
    QVERIFY(tree);
    const QStringList problems = test::density_round(editor, {480, 900}, [&](QStringList&) {
      QList<test::MeasuredRow> rows;
      for (QTreeWidgetItemIterator it(tree); *it; ++it) {
        QWidget* row = tree->itemWidget(*it, 0);
        if (!row) continue;
        row->layout()->activate();
        rows << test::MeasuredRow{row, tree->visualItemRect(*it), (*it)->sizeHint(0), row->sizeHint()};
      }
      return rows;
    }, fill);
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
  }

  void cardsFollowTheDensity_data() {
    QTest::addColumn<QString>("kind");
    QTest::newRow("characters") << "character";
    QTest::newRow("images") << "gallery";
  }

  // A card's size is added up from its parts and its gaps, and set by hand.
  void cardsFollowTheDensity() {
    QFETCH(QString, kind);
    auto* grid = new private_catalog::LibraryGrid(kind, nullptr);
    QJsonArray all;
    for (int i = 0; i < 9; ++i) {
      auto row = character(QString("c%1").arg(i), i == 2 ? "A name far too long for one card of the grid" : "Hero",
                           QJsonArray{"one", "two"});
      if (i == 4) row.insert("status", "");
      if (i % 2) row.insert("via", "From Peer One and one other entry");  // a second line, on images only
      all.append(row);
    }
    const auto fill = [&] { grid->setRows(all); };
    int first_spare = -1;
    const QStringList problems = test::density_round(grid, {900, 900}, [&](QStringList& found) {
      QList<test::MeasuredRow> rows;
      int spare = 1000, column_gap = 1000;
      for (auto* card : grid->findChildren<QPushButton*>(kind == "gallery" ? "libraryThumbnail" : "libraryCard")) {
        card->layout()->activate();
        const QSize parts = card->layout()->sizeHint();
        spare = qMin(spare, card->height() - parts.height());
        // The height has some spare room for the name; how much is compared below.
        rows << test::MeasuredRow{card, card->geometry(), card->size(), {parts.width(), card->height()}};
      }
      std::sort(rows.begin(), rows.end(), [](const auto& a, const auto& b) {
        return std::pair(a.place.y(), a.place.x()) < std::pair(b.place.y(), b.place.x());
      });
      for (qsizetype i = 1; i < rows.size(); ++i)
        if (rows[i].place.y() == rows[i - 1].place.y())
          column_gap = qMin(column_gap, rows[i].place.x() - rows[i - 1].place.right() - 1);
      if (rows.size() != all.size()) found << QString("%1 cards").arg(rows.size());
      if (first_spare < 0) first_spare = spare;
      if (spare != first_spare) found << QString("%1 px to spare in a card, not %2").arg(spare).arg(first_spare);
      if (const int gap = ui::theme_gap(grid, "space_lg"); column_gap != gap)
        found << QString("cards are %1 px apart, not %2").arg(column_gap).arg(gap);
      return rows;
    }, fill);
    QVERIFY2(problems.isEmpty(), qPrintable(problems.join('\n')));
  }

  // Each density has lines of another height, and the cards a person was looking at stay in view.
  void cardGridKeepsItsPlace() {
    ui::install_density_style();
    QWidget window;
    auto* grid = new private_catalog::LibraryGrid("character", &window);
    (new QVBoxLayout(&window))->addWidget(grid);
    window.resize(900, 700);
    test::set_density(window, UiDensity::Comfortable);
    window.show();
    QJsonArray all;
    for (int i = 0; i < 300; ++i) all.append(character(QString("c%1").arg(i), QString("Hero %1").arg(i, 3, 10, QChar('0')), {}));
    grid->setRows(all);
    test::settle();
    auto* area = grid->findChild<QScrollArea*>();
    auto* bar = area->verticalScrollBar();
    const auto top_name = [&] {
      QPair<QPoint, QString> best{{0, 1 << 20}, {}};
      for (auto* card : grid->findChildren<QPushButton*>("libraryCard")) {
        const QPoint at = card->mapTo(area->viewport(), QPoint(0, 0));
        if (at.y() + card->height() / 2 < 0) continue;
        if (at.y() < best.first.y() || (at.y() == best.first.y() && at.x() < best.first.x())) best = {at, card->accessibleName()};
      }
      return best.second;
    };
    bar->setValue(bar->maximum() / 2);
    test::settle();
    const QString looked_at = top_name();
    const int began = bar->value();
    grid->setSelected("c" + QString::number(looked_at.right(3).toInt()));
    const auto selected_in_view = [&] {
      for (auto* card : grid->findChildren<QPushButton*>("libraryCard"))
        if (card->isChecked()) return area->viewport()->rect().intersects(QRect(card->mapTo(area->viewport(), QPoint(0, 0)), card->size()));
      return false;
    };
    QVERIFY(selected_in_view());
    for (const bool hidden : {false, true}) {
      for (const auto density : {UiDensity::Spacious, UiDensity::Compact, UiDensity::Comfortable}) {
        grid->setVisible(!hidden);
        test::set_density(window, density);
        grid->show();
        test::settle();
        QVERIFY2(selected_in_view(), density_id(density).c_str());
      }
    }
    QVERIFY2(qAbs(bar->value() - began) <= 1, qPrintable(QString("%1 became %2").arg(began).arg(bar->value())));
    bar->setValue(bar->maximum());
    for (const auto density : {UiDensity::Compact, UiDensity::Spacious, UiDensity::Comfortable}) {
      test::set_density(window, density);
      QCOMPARE(bar->value(), bar->maximum());
    }

    // A narrower window has fewer cards in a line, and the same card at the top.
    bar->setValue(began);
    test::settle();
    window.resize(640, 700);
    test::settle();
    QVERIFY(selected_in_view());
    window.resize(900, 700);
    test::settle();
    QCOMPARE(bar->value(), began);

    // A list that fits is not one that was scrolled to its end.
    grid->setRows(QJsonArray{all[0], all[1], all[2], all[3], all[4], all[5], all[6], all[7]});
    window.resize(900, 420);
    test::settle();
    bar->setValue(bar->maximum());
    window.resize(900, 1100);
    test::settle();
    QCOMPARE(bar->maximum(), 0);
    window.resize(500, 420);
    test::set_density(window, UiDensity::Spacious);
    QVERIFY(bar->maximum() > 0);
    QCOMPARE(bar->value(), 0);
  }

  void olderBackendRowsRenderAndSaveWithoutNewKeys() {
    const QJsonObject hero{{"kind", "character"}, {"id", "hero"}, {"name", "Hero Fixture"},
                           {"type", "character"}, {"status", "Concept"}, {"refs", QJsonArray{"own"}},
                           {"entity_links", QJsonArray{"one"}}};
    const QJsonObject one{{"kind", "character"}, {"id", "one"}, {"name", "Peer One"},
                          {"type", "character"}, {"status", "Concept"}, {"refs", QJsonArray{"theirs"}},
                          {"entity_links", QJsonArray{"hero"}}};
    const QJsonObject two{{"kind", "character"}, {"id", "two"}, {"name", "Peer Two"},
                          {"type", "character"}, {"status", "Concept"}};
    private_catalog::LibraryPage page([](auto, auto, auto) {}, new QWidget, false, nullptr);
    QJsonObject sent;
    page.write = [&](const QJsonObject& body) { sent = body["listing"].toObject(); };
    page.populate({hero, one, two}, {}, {});
    page.resize(1600, 900);
    page.show();
    page.findChild<QTabWidget*>("libraryTabs")->setCurrentIndex(1);
    auto* editor = page.findChild<QWidget*>("characterEditor");
    auto* grid = page.findChild<QWidget*>("characterGrid");
    auto* role = editor->findChild<QComboBox*>("libraryRole");
    QVERIFY(role);
    QCOMPARE(role->currentText(), "Not set");
    QVERIFY(!role->isEnabled());
    auto* combo = relationCombo(*editor, "one");
    QVERIFY(combo);
    QCOMPARE(combo->currentText(), "Related");
    QVERIFY(!combo->isEnabled());
    auto* save = editor->findChild<QPushButton*>("librarySave");
    const auto withoutNewKeys = [&sent] {
      for (const auto* key : {"role", "entity_relations", "relation_change", "relation_history"})
        if (sent.contains(key)) return QString(key);
      return QString();
    };
    save->click();
    QCOMPARE(sent["id"].toString(), "hero");
    QCOMPARE(withoutNewKeys(), QString());

    // Changing which entities are linked still saves the way the old backend expects.
    editor->findChild<QPushButton*>("libraryEntityLinks")->click();
    auto* list = editor->findChild<QListWidget*>("libraryChoices");
    QVERIFY(list);
    for (int i = 0; i < list->count(); ++i) list->item(i)->setCheckState(Qt::Checked);
    editor->findChild<QDialog*>("libraryPicker")->accept();
    save->click();
    QCOMPARE(sent["entity_links"].toArray(), (QJsonArray{"one", "two"}));
    QCOMPARE(withoutNewKeys(), QString());

    grid->findChild<QCheckBox*>("libraryBasedOnImages")->click();
    QTRY_VERIFY(referencesButton(grid, "hero"));
    QCOMPARE(referencesButton(grid, "hero")->text(), "References (1)");
  }

  void aBusyCatalogSaysReadOnlyAndStaysOpen() {
    Fixture f;
    f.origin.reply("POST " + base + "query", 409, R"({"error":"Conflict"})");
    f.unlock();
    auto* status = f.panel.findChild<QLabel*>("catalogStatus");
    QVERIFY(status);
    QTRY_VERIFY2(status->text().contains("read-only"), qPrintable(status->text()));
    QVERIFY(f.session());
  }

  void aSaveRefusedAsBusySaysSoInsteadOfBlamingTheFields() {
    Fixture f;
    f.unlock();
    QTRY_VERIFY(f.session());
    auto* save = f.panel.findChild<QPushButton*>("catalogSaveReference");
    auto* notice = f.panel.findChild<QLabel*>("catalogNotice");
    QVERIFY(save && notice);
    QTRY_VERIFY(save->isEnabled());
    f.origin.reply("POST " + base + "query", 409, R"({"error":"Conflict"})");
    save->click();
    QTRY_VERIFY2(notice->text().contains("another process is writing"), qPrintable(notice->text()));
    QVERIFY(f.session());
  }

  void listingAndNewReferenceSavesAlsoSayTheCatalogIsBusy() {
    Fixture f;
    f.reply("unlock", R"({"mode":"personal","lease":"fixture-lease"})");  // has Add reference
    f.unlock();
    QTRY_VERIFY(f.session());
    auto* notice = f.panel.findChild<QLabel*>("catalogNotice");
    auto* add = f.panel.findChild<QPushButton*>("catalogAddReference");
    private_catalog::LibraryPage* page = nullptr;
    for (auto* widget : f.panel.findChildren<QWidget*>())
      if (!page) page = dynamic_cast<private_catalog::LibraryPage*>(widget);
    QVERIFY(notice && add && page);
    QTRY_VERIFY(f.panel.findChild<QPushButton*>("catalogSaveReference")->isEnabled());
    f.origin.reply("POST " + base + "query", 409, R"({"error":"Conflict"})");

    page->write({{"op", "save-listing"}, {"listing", QJsonObject{}}});
    QTRY_VERIFY2(notice->text().contains("another process is writing"), qPrintable(notice->text()));

    notice->clear();
    add->click();
    auto* prompt = f.panel.findChild<QInputDialog*>();
    QVERIFY(prompt);
    prompt->setTextValue("Fixture study");
    prompt->accept();
    QTRY_VERIFY2(notice->text().contains("another process is writing"), qPrintable(notice->text()));
  }

  void cancelledOrFailedPilotCanRetry() {
    if (QStandardPaths::findExecutable("cat").isEmpty()) QSKIP("Needs the cat utility");
    qunsetenv("RP_CATALOG_SESSION_ORIGIN");
    qunsetenv("RP_CATALOG_SESSION_TOKEN");
    QTemporaryFile key;
    QVERIFY(key.open() && key.resize(32));
    key.close();
    PilotPanel panel;
    panel.apply_local_access(true, {});
    panel.show();
    auto* status = panel.findChild<QLabel*>("catalogStatus");
    QVERIFY(status);
    QVERIFY(!panel.findChild<QPushButton*>("catalogUnlock"));
    QVERIFY(!panel.findChild<QPushButton*>("catalogRelock"));
    QVERIFY(!panel.pilot && status->text().contains("key"));

    panel.apply_local_access(true, key.fileName().toStdString());
    QVERIFY(panel.pilot);
    QTRY_COMPARE(panel.pilot->state(), QProcess::Running);
    panel.pilot->kill();
    QTRY_VERIFY(!panel.pilot);
    QVERIFY(status->text().contains("unavailable"));
    panel.consider_auto_unlock();  // showing the screen again retries
    QVERIFY(panel.pilot);
    panel.pilot->write("{\"origin\":\"http://example.invalid\",\"mode\":\"personal\",\"token\":\"fixture\"}\n");
    QTRY_VERIFY(!panel.pilot);
    QVERIFY(!qEnvironmentVariableIsSet("RP_CATALOG_SESSION_TOKEN"));

    panel.consider_auto_unlock();
    QVERIFY(panel.pilot);
    const auto pilot = panel.pilot;
    panel.hide();  // leaving the screen no longer closes the catalog
    panel.show();
    QCOMPARE(panel.pilot.data(), pilot.data());
    panel.apply_local_access(false, key.fileName().toStdString());
    QTRY_VERIFY(!panel.pilot);
    QVERIFY(status->text().contains("disabled"));
    QVERIFY(!panel.findChild<QCheckBox*>("catalogAccess"));
    panel.consider_auto_unlock();
    QVERIFY(!panel.pilot);
  }

  void personalPilotUsesItsOwnOriginAndDiesWhenSessionEnds() {
    if (QStandardPaths::findExecutable("cat").isEmpty()) QSKIP("Needs the cat utility");
    qunsetenv("RP_CATALOG_SESSION_ORIGIN");
    qunsetenv("RP_CATALOG_SESSION_TOKEN");
    const auto home = qgetenv("RP_PROVENANCE_HOME");
    QTemporaryFile key;
    QVERIFY(key.open() && key.resize(32));
    key.close();
    test::FakeControl art, catalog;
    ApiClient api{{validate_control_url("http://127.0.0.1:" + std::to_string(art.port())).url, {}}};
    catalog.reply("POST " + base + "unlock", 200,
                  R"({"mode":"personal","lease":"personal-lease"})");
    catalog.reply("POST " + base + "query", 200, rows);
    catalog.reply("POST " + base + "watch", 200, "{}");
    catalog.delay("POST " + base + "watch", 30000);
    PilotPanel panel;
    panel.set_api(&api);
    panel.apply_local_access(true, key.fileName().toStdString());
    panel.show();
    QVERIFY(panel.pilot);
    const QJsonObject handshake{
        {"origin", QString("http://127.0.0.1:%1").arg(catalog.port())},
        {"mode", "personal"}, {"token", "fixture"}};
    panel.pilot->write(QJsonDocument(handshake).toJson(QJsonDocument::Compact) + '\n');
    QTRY_VERIFY(panel.findChild<QWidget*>("catalogSession"));
    QCOMPARE(catalog.count("POST", base + "unlock"), 1);
    QVERIFY(art.seen().isEmpty());
    QVERIFY(!qEnvironmentVariableIsSet("RP_CATALOG_SESSION_TOKEN"));
    QVERIFY(!qEnvironmentVariableIsSet("RP_CATALOG_SESSION_ORIGIN"));
    QCOMPARE(qgetenv("RP_PROVENANCE_HOME"), home);
    panel.end_session();
    QTRY_VERIFY(!panel.pilot);
    QVERIFY(!panel.findChild<QWidget*>("catalogSession"));
  }

  void aPilotStillUpAtTeardownIsAskedToStop() {
    QTemporaryDir dir;
    QVERIFY(dir.isValid());
    const QString script = dir.filePath("pilot.sh");
    const QString started = dir.filePath("started");
    const QString finished = dir.filePath("finished");
    QFile file(script);
    QVERIFY(file.open(QIODevice::WriteOnly));
    // Like the real pilot: runs until stdin closes, then takes a moment to shut down.
    file.write(QStringLiteral("#!/bin/sh\ntouch '%1'\ncat >/dev/null\nsleep 0.3\ntouch '%2'\n")
                   .arg(started, finished)
                   .toUtf8());
    file.close();
    QVERIFY(file.setPermissions(QFile::ReadOwner | QFile::WriteOwner | QFile::ExeOwner));
    qunsetenv("RP_CATALOG_SESSION_ORIGIN");
    qunsetenv("RP_CATALOG_SESSION_TOKEN");
    const auto configured = qgetenv("RP_PROVENANCE_PYTHON");
    qputenv("RP_PROVENANCE_PYTHON", script.toUtf8());
    const auto restore = qScopeGuard([configured] {
      if (configured.isNull()) qunsetenv("RP_PROVENANCE_PYTHON");
      else qputenv("RP_PROVENANCE_PYTHON", configured);
    });
    QTemporaryFile key;
    QVERIFY(key.open() && key.resize(32));
    key.close();

    // The production factory, not PilotPanel: the guarantee belongs to the process it makes.
    auto panel = std::make_unique<PrivateCatalogWidget>();
    panel->apply_local_access(true, key.fileName().toStdString());
    panel->show();
    QPointer<QProcess> pilot;
    for (auto* process : qApp->findChildren<QProcess*>(Qt::FindDirectChildrenOnly))
      if (process->program() == script) pilot = process;
    QVERIFY(pilot);
    QTRY_VERIFY(QFile::exists(started));

    // No event loop runs from here on, as after QCoreApplication::exec() has returned, so
    // neither aboutToQuit nor the kill timer can stop it. qApp deletes it last.
    panel.reset();
    QTest::failOnWarning(QRegularExpression("QProcess: Destroyed while process"));
    delete pilot.data();
    QVERIFY2(QFile::exists(finished), "the pilot was killed before it could shut down");
  }

  void explicitLaunchRespectsAccountAccessAndKeepsSessionOpen() {
    Fixture f;
    f.panel.apply_local_access(false, {});
    f.unlock();
    QCOMPARE(f.calls("unlock"), 0);
    QVERIFY(!f.panel.findChild<QCheckBox*>("catalogAccess"));
    QVERIFY(f.panel.findChild<QLabel*>("catalogStatus")->text().contains("disabled"));
    f.panel.apply_local_access(true, {});
    QTRY_VERIFY(f.session());
    QVERIFY(!f.panel.findChild<QPushButton*>("catalogUnlock"));
    QVERIFY(!f.panel.findChild<QPushButton*>("catalogRelock"));
    f.panel.hide();
    f.panel.show();
    f.panel.consider_auto_unlock();
    QVERIFY(f.session());
    QCOMPARE(f.calls("unlock"), 1);
    QCOMPARE(f.calls("lock"), 0);
    f.panel.apply_local_access(false, {});
    QVERIFY(!f.session());
    QTRY_COMPARE(f.calls("lock"), 1);
  }

  void hybridRequiresCapabilitySeedAndImageWeight() {
    QList<QJsonObject> searches;
    QList<ApiCallback> pending;
    private_catalog::DiscoveryPage page(
        [&](const QString& route, const QJsonObject& body, ApiCallback done) {
          if (route != "query") return;
          searches.append(body);
          pending.append(std::move(done));
        }, {}, nullptr);
    auto* hybrid = page.findChild<QCheckBox*>("catalogHybrid");
    auto* seed = page.findChild<QComboBox*>("catalogSearchSeed");
    auto* dino = page.findChild<QSpinBox*>("catalogDinoWeight");
    auto* siglip = page.findChild<QSpinBox*>("catalogSiglipWeight");
    auto* results = page.findChild<QTableWidget*>("catalogSearchResults");
    auto* details = page.findChild<QLabel*>("catalogMatchDetails");
    auto* status = page.findChild<QLabel*>("catalogSearchStatus");
    QVERIFY(hybrid && seed && dino && siglip && results && details && status);
    page.show();
    const QJsonArray refs{QJsonObject{{"ref_id", "ref-1"}, {"label", "Blue"}}};
    page.set_choices(refs, {}, false);
    page.use_seed("ref-1");
    QVERIFY(!hybrid->isVisible() && !hybrid->isEnabled());
    page.search();
    QCOMPARE(searches.size(), 1);
    QVERIFY(!searches.last().contains("weights"));

    page.set_choices(refs, {}, true);
    QVERIFY(hybrid->isVisible() && hybrid->isEnabled() && !hybrid->isChecked());
    hybrid->click();
    page.search();
    QCOMPARE(searches.last().value("seed_ref_id").toString(), "ref-1");
    const QJsonObject initial{{"tags", 50}, {"dinov2", 25}, {"siglip", 25}};
    QCOMPARE(searches.last().value("weights").toObject(), initial);
    ApiResponse reply;
    reply.ok = true;
    reply.json = QJsonDocument::fromJson(R"({"total":1,"query_tags":[],
      "weights":{"tags":0.5,"dinov2":0.25,"siglip":0.25},
      "rows":[{"ref_id":"ref-2","label":"Yellow","tags":[],"matched_tags":[],
               "score":0.301,"components":{"tags":0,"dinov2":-0.2,"siglip":0.608}}]})");
    pending.takeLast()(reply);
    QCOMPARE(results->rowCount(), 1);
    QVERIFY(!results->isColumnHidden(1));
    QCOMPARE(results->item(0, 1)->text(), "30.10%");
    QVERIFY(details->text().contains("DINOv2 cosine -0.200 (25.0%)"));
    QVERIFY(details->text().contains("SigLIP cosine 0.608"));
    dino->setValue(0);
    QVERIFY(details->text().isEmpty() && results->rowCount() == 0);
    page.search();
    QCOMPARE(searches.last().value("weights").toObject().value("dinov2").toInt(-1), 0);
    siglip->setValue(0);
    page.search();
    QCOMPARE(searches.size(), 3);
    QVERIFY(status->text().contains("positive weight"));
    pending.takeLast()(reply);
    QCOMPARE(results->rowCount(), 0);
    QVERIFY(status->text().contains("positive weight"));
    seed->setCurrentIndex(0);
    QVERIFY(!hybrid->isChecked() && !hybrid->isEnabled());
    page.search();
    QVERIFY(!searches.last().contains("weights"));
  }

  void supersededDiscoveryCannotRepopulateResults() {
    // Hold only discovery replies so we can deliver them in reverse order
    // without depending on network timing or the search debounce interval.
    QList<ApiCallback> pending;
    auto answer = [](const QByteArray& body) {
      ApiResponse response;
      response.status = 200;
      response.ok = true;
      response.json = QJsonDocument::fromJson(body);
      return response;
    };
    private_catalog::CatalogWorkspace workspace(
        [&](const QString& route, const QJsonObject& body, ApiCallback done) {
          if (route != "query") return;
          if (body.value("op").toString() == "discover")
            pending.append(std::move(done));
          else
            done(answer(rows));
        }, nullptr);
    workspace.show();
    workspace.open();
    workspace.findChild<QTabWidget*>("catalogPages")->setCurrentIndex(4);
    QTRY_COMPARE(pending.size(), 1);
    auto* exclude = workspace.findChild<QLineEdit*>("catalogExcludeTags");
    auto* results = workspace.findChild<QTableWidget*>("catalogSearchResults");
    auto* status = workspace.findChild<QLabel*>("catalogSearchStatus");
    QVERIFY(exclude && results && status);
    exclude->setText("amber");
    QTRY_COMPARE(pending.size(), 2);
    pending.takeLast()(answer(R"({"rows":[],"total":0,"query_tags":[]})"));
    QVERIFY(status->text().contains("No matches"));
    pending.takeFirst()(answer(R"({"total":1,"query_tags":[],"rows":[
      {"ref_id":"ref-1","label":"Private fixture","tags":["amber"],"score":0,
       "matched_tags":[],"families":[]}]})"));
    QCOMPARE(results->rowCount(), 0);
    QVERIFY(status->text().contains("No matches"));
  }

  void selectImagesNeedsAHandlerASavedEntryAndNoEdits() {
    private_catalog::LibraryEditor editor("character", nullptr);
    auto* images = editor.findChild<QPushButton*>("libraryImageFiles");
    auto* references = editor.findChild<QPushButton*>("libraryImages");
    QVERIFY(images && references);
    QCOMPARE(images->text(), "Select Images");
    QCOMPARE(references->text(), "Select References");
    const QJsonObject entry{{"kind", "character"}, {"id", "guide"}, {"name", "Guide"},
                            {"type", "character"}, {"status", "Concept"}};
    editor.setEntry(entry, QJsonArray{entry}, {});
    QVERIFY(!images->isVisibleTo(&editor));  // no handler, as in the synthetic pilot

    QList<QPair<QString, QStringList>> sent;
    editor.setImageImport([&](QString id, QStringList files) { sent.append({id, files}); });
    QVERIFY(images->isVisibleTo(&editor) && images->isEnabled());
    editor.addImageFiles({"/fixture/front.png"});
    QCOMPARE(sent.size(), 1);
    QCOMPARE(sent.first().first, "guide");
    QCOMPARE(sent.first().second, QStringList{"/fixture/front.png"});

    editor.findChild<QPlainTextEdit*>("libraryNotes")->setPlainText("unsaved");
    editor.addImageFiles({"/fixture/back.png"});
    QCOMPARE(sent.size(), 1);
    QVERIFY(editor.findChild<QMessageBox*>("libraryImagesUnsaved"));

    editor.setEntry({}, {}, {});
    QVERIFY(!images->isEnabled());
  }

  void selectedImagesStayLinkedThroughSelectReferences() {
    bool added = false;
    QJsonObject request;
    const auto answer = [](const QJsonObject& body) {
      ApiResponse response;
      response.status = 200;
      response.ok = true;
      response.json = QJsonDocument(body);
      return response;
    };
    private_catalog::CatalogWorkspace workspace(
        [&](const QString& route, const QJsonObject& body, ApiCallback done) {
          if (route != "query") return;
          const auto op = body.value("op").toString();
          if (op == "add-images") {
            request = body;
            added = true;
            done(answer({{"ok", true}, {"id", "source:fixture"}, {"linked", 1}}));
            return;
          }
          QJsonArray refs, linked;
          if (added) {
            refs.append(QJsonObject{{"ref_id", "ref-new"}, {"label", "front"}});
            linked.append("ref-new");
          }
          done(answer({{"refs", refs},
                       {"listings", QJsonArray{QJsonObject{{"kind", "source"}, {"id", "source:fixture"},
                            {"name", "Fixture series"}, {"type", "anime"}, {"refs", linked}}}},
                       {"cards", QJsonArray{}}, {"rows", QJsonArray{}}}));
        }, nullptr, true);
    workspace.show();
    workspace.open();
    auto* editor = static_cast<private_catalog::LibraryEditor*>(
        workspace.findChild<QWidget*>("sourceEditor"));
    QVERIFY(editor);
    editor->addImageFiles({"/fixture/front.png"});
    QCOMPARE(request.value("listing").toString(), "source:fixture");
    QCOMPARE(request.value("paths").toArray(), QJsonArray{"/fixture/front.png"});
    QVERIFY(workspace.findChild<QLabel*>("catalogNotice")->text().startsWith("Linked 1 images"));

    editor->findChild<QPushButton*>("libraryImages")->click();
    auto* choices = editor->findChild<QListWidget*>("libraryChoices");
    QVERIFY(choices);
    QCOMPARE(choices->count(), 1);
    QCOMPARE(choices->item(0)->text(), "front");
    QCOMPARE(choices->item(0)->checkState(), Qt::Checked);
    editor->findChild<QDialog*>("libraryPicker")->accept();
    QVERIFY(!editor->dirty());  // OK with nothing changed must not unlink the new image
  }

  void imageMenuUnlinksLocallyAndConfirmsGlobalDeletion() {
    QJsonArray linked{"a", "b", "c", "d", "e", "f"}, refs;
    for (const auto& id : linked) refs.append(QJsonObject{{"ref_id", id}, {"label", id}});
    QJsonObject request;
    private_catalog::CatalogWorkspace workspace(
        [&](const QString& route, const QJsonObject& body, ApiCallback done) {
          if (route != "query") return;
          const auto op = body["op"].toString();
          if (op == "unlink-ref" || op == "delete-ref") {
            request = body;
            linked.removeAt(linked.toVariantList().indexOf(body["ref_id"].toVariant()));
            if (op == "delete-ref")
              for (int i = 0; i < refs.size(); ++i)
                if (refs[i].toObject()["ref_id"] == body["ref_id"]) refs.removeAt(i);
          }
          ApiResponse reply;
          reply.ok = true;
          reply.status = 200;
          QJsonObject row{{"kind", "source"}, {"name", "Story"}, {"id", "series"}, {"refs", linked}};
          reply.json = QJsonDocument(QJsonObject{{"ok", true}, {"refs", refs}, {"listings", QJsonArray{row}}});
          done(reply);
        }, nullptr, true);
    workspace.resize(1500, 900);
    workspace.show();
    workspace.open();
    auto action = [](QWidget* target, const char* name) {
      auto pos = target->rect().center();
      QContextMenuEvent event(QContextMenuEvent::Mouse, pos, target->mapToGlobal(pos));
      QApplication::sendEvent(target, &event);
      auto* menu = target->findChild<QMenu*>();
      if (!menu) return false;
      auto* item = menu->findChild<QAction*>(name);
      menu->hide();
      if (!item || !item->isEnabled()) return false;
      item->trigger();
      return true;
    };
    auto* editor = workspace.findChild<QWidget*>("sourceEditor");
    QLabel* first = nullptr;
    for (auto* image : editor->findChildren<QLabel*>())
      if (image->property("libraryRef") == "a") first = image;
    QVERIFY(first);
    QVERIFY(action(first, "libraryUnlinkImage"));
    QCOMPARE(request, (QJsonObject{{"op", "unlink-ref"}, {"listing", "series"}, {"ref_id", "a"}}));
    auto* more = editor->findChild<QPushButton*>("libraryMoreImages");
    QVERIFY(more);
    more->click();
    auto* window = workspace.findChild<QDialog*>("libraryAllImages");
    QVERIFY(window);
    QTRY_COMPARE(window->findChildren<QPushButton*>("libraryThumbnail").size(), 5);
    auto* tile = window->findChild<QPushButton*>("libraryThumbnail");
    const auto id = tile->property("id").toString();
    QVERIFY(action(tile, "libraryDeleteImage"));
    QPointer<QMessageBox> box = window->findChild<QMessageBox*>();
    QVERIFY(box && box->checkBox() && !box->checkBox()->isChecked());
    QCOMPARE(box->defaultButton(), box->button(QMessageBox::Cancel));
    box->button(QMessageBox::Cancel)->click();
    QTRY_VERIFY(!box);
    QCOMPARE(request["op"].toString(), "unlink-ref");
    QVERIFY(action(tile, "libraryDeleteImage"));
    box = window->findChild<QMessageBox*>();
    QVERIFY(box);
    box->checkBox()->setChecked(true);
    box->button(QMessageBox::Yes)->click();
    QCOMPARE(request, (QJsonObject{{"op", "delete-ref"}, {"ref_id", id}, {"delete_files", true}}));
    QTRY_COMPARE(window->findChildren<QPushButton*>("libraryThumbnail").size(), 4);
    QVERIFY(window->isVisible());
    QCOMPARE(window->windowTitle(), "Linked images (4)");
  }

  void moreButtonAndDoubleClicksReportTheRightImages() {
    private_catalog::LibraryEditor editor("source", nullptr);
    QJsonArray refs, linked;
    QStringList ids;
    for (int i = 0; i < 7; ++i) {
      ids << QString("ref-%1").arg(i);
      linked.append(ids.last());
      refs.append(QJsonObject{{"ref_id", ids.last()}, {"label", ids.last()}});
    }
    QStringList all;
    QList<QPair<QStringList, int>> opened;
    editor.openAllImages = [&](QStringList images) { all = images; };
    editor.openImages = [&](QStringList images, int index) { opened.append({images, index}); };
    const QJsonObject entry{{"kind", "source"}, {"id", "series"}, {"name", "Series"}, {"type", "anime"},
                            {"cover", "ref-5"}, {"refs", linked}};
    editor.setEntry(entry, QJsonArray{entry}, refs);

    auto* more = editor.findChild<QPushButton*>("libraryMoreImages");
    QVERIFY(more);
    QCOMPARE(more->text(), "+3");
    more->click();
    QCOMPARE(all, ids);

    QLabel *third = nullptr, *cover = nullptr;
    for (auto* label : editor.findChildren<QLabel*>()) {
      if (!label->property("libraryImage").toBool()) continue;
      if (label->property("libraryIndex").toInt() == 2) third = label;
      if (label->property("libraryIndex").toInt() == -1) cover = label;
    }
    QVERIFY(third && cover);
    QTest::mouseDClick(third, Qt::LeftButton);
    QCOMPARE(opened.size(), 1);
    QCOMPARE(opened.last(), qMakePair(ids, 2));
    QTest::mouseDClick(cover, Qt::LeftButton);
    QCOMPARE(opened.size(), 2);
    QCOMPARE(opened.last(), qMakePair(QStringList{"ref-5"}, 0));
  }

  void doubleClickOnACardCoverOpensTheImageAndTheRestOpensReferences() {
    private_catalog::LibraryGrid grid("source", nullptr);
    QStringList opened, galleries;
    grid.opened = [&](QString id, QString) { opened << id; };
    grid.gallery = [&](QString id) { galleries << id; };
    grid.resize(900, 700);
    grid.setRows(QJsonArray{QJsonObject{{"kind", "source"}, {"id", "series"}, {"name", "Series"},
                                        {"type", "anime"}, {"cover", "ref-cover"}}});
    grid.show();
    QVERIFY(QTest::qWaitForWindowExposed(&grid));
    auto* cover = grid.findChild<QLabel*>("libraryCover");
    auto* name = grid.findChild<QLabel*>("libraryName");
    QVERIFY(cover && name);
    auto* card = qobject_cast<QPushButton*>(cover->parentWidget());
    QVERIFY(card);
    QTRY_VERIFY(cover->height() > 40);

    QTest::mouseDClick(card, Qt::LeftButton, {}, cover->geometry().center());
    QCOMPARE(opened, QStringList{"ref-cover"});
    QVERIFY(galleries.isEmpty());
    QTest::mouseDClick(card, Qt::LeftButton, {}, name->geometry().center());
    QCOMPARE(galleries, QStringList{"series"});
    QCOMPARE(opened.size(), 1);
  }

  void gameCardsShowTheirCoverOrAConceptForDisplayOnly() {
    // Ids only. Concepts: a canonical locked one wins over a newer approved one; otherwise the
    // newest non-rejected concept; otherwise the first linked reference; otherwise nothing.
    auto conceptAsset = [](const char* id, const char* game, const char* state, const char* created, int version,
                      bool canonical = false) {
      return QJsonObject{{"id", id}, {"game_id", game}, {"kind", "concept"}, {"state", state},
                         {"created", created}, {"version", version}, {"canonical", canonical},
                         {"name", id}, {"paths", QJsonArray{}}, {"inspirations", QJsonArray{}}};
    };
    const QJsonArray assets{
        conceptAsset("c-old", "g-locked", "approved", "2026-02-01", 3),
        conceptAsset("c-lock", "g-locked", "locked", "2026-01-01", 2, true),
        conceptAsset("c-v1", "g-latest", "approved", "2026-02-01", 1),
        conceptAsset("c-v2", "g-latest", "draft", "2026-02-01", 2),
        conceptAsset("c-rej", "g-latest", "rejected", "2026-04-01", 3),
        QJsonObject{{"id", "m-1"}, {"game_id", "g-refs"}, {"kind", "model"}, {"state", "locked"},
                    {"created", "2026-05-01"}, {"version", 1}, {"canonical", true}}};
    QJsonArray refs, many, links;
    for (int i = 0; i < 6; ++i) {
      const auto id = QString("ref-%1").arg(i);
      refs.append(QJsonObject{{"ref_id", id}, {"label", "Study " + id}});
      many.append(id);
      links.append(QJsonObject{{"kind", "ref"}, {"id", id}, {"role", "pose"}, {"note", ""}});
    }
    auto game = [](const char* id, const char* role, QString cover, QJsonArray refIds = {},
                   QJsonArray inspirations = {}) {
      return QJsonObject{{"id", id}, {"name", QString("Name %1").arg(id)}, {"status", "Concept"},
                         {"notes", ""}, {"kind", "game"}, {"cover", cover},
                         {"tags", QJsonObject{{"Role", QJsonArray{role}}, {"Traits", QJsonArray{"calm", "tall"}}}},
                         {"refs", refIds}, {"inspirations", inspirations}};
    };
    const QJsonObject overview{
        {"game_characters",
         QJsonArray{game("g-cover", "Staff", "ref-0", QJsonArray{"ref-1"},
                         QJsonArray{QJsonObject{{"kind", "ref"}, {"id", "ref-1"}, {"role", "pose"}, {"note", ""}}}),
                    game("g-locked", "Enemies", ""), game("g-latest", "Playable", ""),
                    game("g-refs", "Staff", "", many, links), game("g-none", "Staff", "")}},
        {"game_assets", assets},
        {"inspiration_roles", QJsonArray{"other", "pose"}},
        {"refs", refs},
        {"listings", QJsonArray{}}};
    QCOMPARE(private_catalog::gameDisplayCover(overview["game_characters"].toArray()[1].toObject(), assets),
             "asset:c-lock");

    QStringList fetched, all;
    QList<QJsonObject> writes;
    QTabWidget tabs;
    auto* library = new private_catalog::GameLibrary(
        [&](const QString&, const QJsonObject& body, ApiCallback) { fetched << body["ref_id"].toString(); }, &tabs);
    tabs.addTab(library, "Game characters");
    QPixmap solid(64, 64);
    solid.fill(Qt::darkCyan);
    library->thumbnail = [&](QLabel* label, QString id) {
      label->setProperty("libraryRef", id);
      label->setPixmap(solid);
    };
    library->write = [&](QJsonObject request) { writes << request; };
    library->openAllImages = [&](QStringList ids) { all = ids; };
    tabs.resize(1580, 1000);
    tabs.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tabs));
    library->populate(overview, {});

    const QHash<QString, QString> expected{{"g-cover", "ref-0"}, {"g-locked", "asset:c-lock"},
                                           {"g-latest", "asset:c-v2"}, {"g-refs", "ref-0"}, {"g-none", ""}};
    auto card = [&](const QString& id) -> QPushButton* {
      for (auto* item : library->findChildren<QPushButton*>("libraryCard"))
        if (item->property("id") == id) return item;
      return nullptr;
    };
    QTRY_VERIFY(card("g-none"));
    for (auto it = expected.begin(); it != expected.end(); ++it) {
      auto* item = card(it.key());
      QVERIFY2(item, qPrintable(it.key()));
      QCOMPARE(item->size(), QSize(180, 228));
      QCOMPARE(item->property("cover").toString(), it.value());
      auto* cover = item->findChild<QLabel*>("libraryCover");
      QVERIFY(cover);
      QCOMPARE(cover->size(), QSize(130, 130));
      QCOMPARE(cover->pixmap().isNull(), it.value().isEmpty());
      if (it.value().isEmpty()) QCOMPARE(cover->text(), "No image");
      QCOMPARE(item->findChild<QLabel*>("libraryName")->text(), "Name " + it.key());
      const auto badges = item->findChildren<QLabel*>("libraryBadge");
      QCOMPARE(badges.size(), 2);
      QCOMPARE(badges[1]->text(), "Concept");
      auto* count = item->findChild<QPushButton*>("libraryReferences");
      QVERIFY(count);
      QCOMPARE(count->text(), QString("References (%1)").arg(it.key() == "g-refs" ? 6 : it.key() == "g-cover"));
    }
    QCOMPARE(card("g-locked")->findChildren<QLabel*>("libraryBadge")[0]->text(), "Enemies");

    auto* portrait = library->findChild<QLabel*>("libraryPortrait");
    QVERIFY(portrait && portrait->property("libraryImage").toBool());
    QCOMPARE(portrait->size(), QSize(160, 160));
    auto chips = [&] {
      QStringList out;
      for (auto* chip : library->findChild<QWidget*>("gameTraitChips")->findChildren<QLabel*>("libraryTag"))
        out << chip->text();
      return out;
    };
    // A coverless row shows its concept, says so, and saves no cover.
    card("g-locked")->click();
    QCOMPARE(portrait->property("libraryRef").toString(), "asset:c-lock");
    QVERIFY(portrait->property("displayOnly").toBool());
    QCOMPARE(chips(), (QStringList{"calm", "tall"}));
    library->findChild<QPushButton*>("gameSave")->click();
    QCOMPARE(writes.size(), 1);
    QCOMPARE(writes.last()["listing"].toObject()["cover"].toString(), QString());
    QVERIFY(!writes.last()["listing"].toObject().contains("cover_data"));

    // A row with a cover shows that cover; clearing it falls back for display and saves none.
    card("g-cover")->click();
    QCOMPARE(portrait->property("libraryRef").toString(), "ref-0");
    QVERIFY(!portrait->property("displayOnly").toBool());
    library->findChild<QPushButton*>("gameClearCover")->click();
    QCOMPARE(portrait->property("libraryRef").toString(), "ref-1");
    QVERIFY(portrait->property("displayOnly").toBool());
    library->findChild<QPushButton*>("gameSave")->click();
    QCOMPARE(writes.last()["listing"].toObject()["cover"].toString(), QString());
    QCOMPARE(writes.last()["listing"].toObject()["id"].toString(), "g-cover");

    // Linked images: four thumbnails, then +N; double-clicks open the full-screen viewer.
    card("g-refs")->click();
    QCoreApplication::processEvents();
    const auto strip = library->findChildren<QLabel*>("gameLinkedImage");
    QCOMPARE(strip.size(), 4);
    QCOMPARE(strip[2]->property("libraryRef").toString(), "ref-2");
    auto* more = library->findChild<QPushButton*>("libraryMoreImages");
    QVERIFY(more);
    QCOMPARE(more->text(), "+2");
    more->click();
    QCOMPARE(all, (QStringList{"ref-0", "ref-1", "ref-2", "ref-3", "ref-4", "ref-5"}));
    fetched.clear();
    QTest::mouseDClick(strip[2], Qt::LeftButton);
    QTRY_COMPARE(fetched, QStringList{"ref-2"});
    for (auto* viewer : library->findChildren<QDialog*>()) viewer->close();
    fetched.clear();
    QTest::mouseDClick(portrait, Qt::LeftButton);
    QTRY_COMPARE(fetched, QStringList{"ref-0"});
    for (auto* viewer : library->findChildren<QDialog*>()) viewer->close();
    // The strip follows an unlink before any save.
    auto* table = library->findChild<QTableWidget*>("inspirationLinks");
    table->removeRow(0);
    table->removeRow(0);
    QTRY_VERIFY(!library->findChild<QPushButton*>("libraryMoreImages"));
    QCOMPARE(library->findChildren<QLabel*>("gameLinkedImage").size(), 4);
    card("g-none")->click();
    QCOMPARE(portrait->property("libraryRef").toString(), QString());
    QCOMPARE(portrait->text(), "No image");
    QVERIFY(library->findChildren<QLabel*>("gameLinkedImage").isEmpty());
  }

  void gameRoleCanBeNotSetAndThenSavesNoRole() {
    // Migrated rows with no known role must not turn into Staff on their first save.
    auto game = [](const char* id, QJsonObject tags) {
      return QJsonObject{{"id", id}, {"name", QString("Name %1").arg(id)}, {"status", "Concept"}, {"notes", ""},
                         {"kind", "game"}, {"cover", ""}, {"tags", tags}, {"refs", QJsonArray{}},
                         {"inspirations", QJsonArray{}}};
    };
    const QJsonObject overview{
        {"game_characters",
         QJsonArray{game("g-unset", QJsonObject{{"Traits", QJsonArray{"calm"}}}),
                    game("g-staff", QJsonObject{{"Role", QJsonArray{"Staff"}}}),
                    game("g-odd", QJsonObject{{"Role", QJsonArray{"Enemies"}}})}},
        {"game_assets", QJsonArray{}},
        {"inspiration_roles", QJsonArray{"other"}},
        {"refs", QJsonArray{}},
        {"listings", QJsonArray{}}};
    QList<QJsonObject> writes;
    QTabWidget tabs;
    auto* library = new private_catalog::GameLibrary([](const QString&, const QJsonObject&, ApiCallback) {}, &tabs);
    tabs.addTab(library, "Game characters");
    library->write = [&](QJsonObject request) { writes << request; };
    tabs.resize(1580, 1000);
    tabs.show();
    QVERIFY(QTest::qWaitForWindowExposed(&tabs));
    library->populate(overview, {});
    auto card = [&](const QString& id) -> QPushButton* {
      for (auto* item : library->findChildren<QPushButton*>("libraryCard"))
        if (item->property("id") == id) return item;
      return nullptr;
    };
    QTRY_VERIFY(card("g-unset"));
    auto* role = library->findChild<QComboBox*>("gameRole");
    auto* save = library->findChild<QPushButton*>("gameSave");
    QVERIFY(role && save);
    // The same options as the Role field on the Characters subtab, plus Not set.
    auto items = [](const QComboBox* box) {
      QStringList texts;
      for (int i = 0; i < box->count(); ++i) texts << box->itemText(i);
      return texts;
    };
    const QStringList offered{"Not set", "Staff", "Boss", "Elite", "Playable", "Mob", "Event", "Other"};
    QCOMPARE(items(role), offered);
    QCOMPARE(card("g-unset")->findChildren<QLabel*>("libraryBadge")[0]->text(), "Not set");

    // A row with no Role shows Not set and saves without a Role tag; its other tags stay.
    card("g-unset")->click();
    QCOMPARE(role->currentText(), "Not set");
    save->click();
    QCOMPARE(writes.size(), 1);
    auto tags = writes.last()["listing"].toObject()["tags"].toObject();
    QVERIFY(!tags.contains("Role"));
    QCOMPARE(tags["Traits"].toArray(), QJsonArray{"calm"});

    // A set role can be cleared back to Not set, and a role this editor does not list is kept.
    card("g-staff")->click();
    QCOMPARE(role->currentText(), "Staff");
    role->setCurrentIndex(0);
    save->click();
    QVERIFY(!writes.last()["listing"].toObject()["tags"].toObject().contains("Role"));
    card("g-odd")->click();
    QCOMPARE(role->currentText(), "Enemies");
    save->click();
    QCOMPARE(writes.last()["listing"].toObject()["tags"].toObject()["Role"].toArray(), QJsonArray{"Enemies"});
    card("g-staff")->click();
    QCOMPARE(items(role), offered);

    // The coverage filter can list just the rows with no role.
    // The coverage page is its own tab, so it hangs off the tab widget, not the library.
    auto* filter = tabs.findChild<QComboBox*>("coverageRole");
    auto* matrix = tabs.findChild<QTableWidget*>("coverageTable");
    QVERIFY(filter && matrix);
    QCOMPARE(items(filter), QStringList{"All roles"} + offered);
    filter->setCurrentText("Not set");
    QCOMPARE(matrix->rowCount(), 1);
    QCOMPARE(matrix->item(0, 0)->text(), "Name g-unset");
    QCOMPARE(matrix->item(0, 1)->text(), "Not set");
    filter->setCurrentText("Staff");
    QCOMPARE(matrix->rowCount(), 1);
    QCOMPARE(matrix->item(0, 0)->text(), "Name g-staff");
  }

  void viewerCyclesThroughImagesAndDropsStaleReplies() {
    QStringList asked;
    QList<ApiCallback> pending;
    const auto png = [](int width) {
      QImage image(width, 20, QImage::Format_RGB32);
      image.fill(Qt::red);
      QBuffer bytes;
      bytes.open(QIODevice::WriteOnly);
      image.save(&bytes, "PNG");
      ApiResponse response;
      response.status = 200;
      response.ok = true;
      response.raw_body = bytes.data();
      return response;
    };
    QPointer<private_catalog::LibraryViewer> viewer = new private_catalog::LibraryViewer(
        [&](const QString& route, const QJsonObject& body, ApiCallback done) {
          QCOMPARE(route, "preview");
          asked << body.value("ref_id").toString();
          pending.append(std::move(done));
        },
        {{"a", "First", {}}, {"b", "Second", {}}, {"c", "Third", {}}}, 0, nullptr);
    auto* shown = viewer->findChild<QLabel*>("libraryViewerImage");
    QVERIFY(shown);
    QCOMPARE(asked, QStringList{"a"});
    viewer->findChild<QPushButton*>("libraryViewerPrevious")->click();  // wraps to the last
    QCOMPARE(asked, (QStringList{"a", "c"}));
    pending[0](png(31));  // the reply for the image we left
    QTest::qWait(100);    // time to decode it, if it were taken
    QVERIFY(shown->pixmap().isNull());
    {
      rp::dashboard::test::HoldJobs hold;
      pending[1](png(47));
      QVERIFY(shown->pixmap().isNull());  // decoded off the GUI thread
      QCOMPARE(shown->text(), "Loading…");
    }
    QTRY_COMPARE(shown->pixmap().width(), 47);  // small images are not upscaled
    QVERIFY(viewer->windowTitle().startsWith("Third [100%]"));
    QVERIFY(viewer->windowTitle().endsWith("(3/3)"));
    QTest::keyClick(viewer.data(), Qt::Key_R);
    QTRY_COMPARE(shown->pixmap().size(), QSize(20, 47));  // rotated
    viewer->findChild<QPushButton*>("libraryViewerNext")->click();
    QCOMPARE(asked.last(), "a");
    pending[2](ApiResponse{});
    QTRY_COMPARE(shown->text(), "Preview unavailable");
    delete viewer;
  }

  void latePreviewCannotReplaceNewSelection() {
    QList<ApiCallback> previews;
    private_catalog::DiscoveryPage page(
        [&](const QString& route, const QJsonObject&, ApiCallback done) {
          if (route == "preview") {
            previews.append(std::move(done));
            return;
          }
          ApiResponse response;
          response.ok = true;
          response.json = QJsonDocument::fromJson(R"({"total":2,"query_tags":[],"rows":[
            {"ref_id":"ref-1","label":"Red"},{"ref_id":"ref-2","label":"Blue"}]})");
          done(response);
        }, {}, nullptr);
    page.search();
    auto* results = page.findChild<QTableWidget*>("catalogSearchResults");
    auto* preview = page.findChild<QLabel*>("catalogResultPreview");
    QVERIFY(results && preview);
    QCOMPARE(previews.size(), 1);
    results->setCurrentCell(1, 0);
    QCOMPARE(previews.size(), 2);
    for (const auto colour : {Qt::blue, Qt::red}) {
      QImage swatch(2, 2, QImage::Format_RGB32);
      swatch.fill(colour);
      ApiResponse response;
      response.ok = true;
      QBuffer buffer(&response.raw_body);
      QVERIFY(buffer.open(QIODevice::WriteOnly));
      QVERIFY(swatch.save(&buffer, "PNG"));
      buffer.close();
      previews.takeLast()(response);
      QVERIFY(!preview->pixmap().isNull());
      QCOMPARE(preview->pixmap().toImage().pixelColor(0, 0), QColor(Qt::blue));
    }
  }

  void endingTheSessionClearsEditsAndLateReplies() {
    Fixture f;
    auto enabled = QJsonDocument::fromJson(rows).object();
    enabled.insert("hybrid_available", true);
    f.reply("query", QJsonDocument(enabled).toJson());
    f.unlock();
    QTRY_VERIFY(f.session());
    QTRY_VERIFY(f.panel.findChild<QListWidget*>("catalogReferences")->count() == 1);
    QTRY_VERIFY(f.calls("preview") == 1);
    QPointer<QWidget> session = f.session();
    QPointer<QLineEdit> field = f.panel.findChild<QLineEdit*>("catalogNote");
    QVERIFY(field);
    field->setText("unsaved synthetic canary");
    f.panel.findChild<QTabWidget*>("catalogPages")->setCurrentIndex(4);
    f.panel.findChild<QComboBox*>("catalogSearchSeed")->setCurrentIndex(1);
    QPointer<QCheckBox> hybrid = f.panel.findChild<QCheckBox*>("catalogHybrid");
    QPointer<QSpinBox> weight = f.panel.findChild<QSpinBox*>("catalogDinoWeight");
    QVERIFY(hybrid && hybrid->isVisible() && hybrid->isEnabled() && weight);
    hybrid->click();
    weight->setValue(89);
    f.panel.end_session();
    QVERIFY(!session && !field && !f.session() && !hybrid && !weight);
    QTRY_COMPARE(f.calls("lock"), 1);
    QTest::qWait(550);  // the old preview reply is now deliverable
    QVERIFY(!f.session());
    QVERIFY(!f.panel.findChild<QLabel*>("catalogPreview"));
    QVERIFY(f.panel.findChild<QLabel*>("catalogStatus")->text().contains("Closed"));
  }

  void leavingAndReturningKeepsTheOpenSession() {
    Fixture f;
    f.unlock();
    QTRY_VERIFY(f.session());
    f.panel.hide();
    f.panel.show();
    QTest::qWait(100);
    QVERIFY(f.session());
    QCOMPARE(f.calls("unlock"), 1);
    QCOMPARE(f.calls("lock"), 0);
  }

  void lateGrantIsRevokedWhenTheSessionIsEnded() {
    Fixture f;
    f.delay("unlock", 120);
    f.unlock();
    QTRY_COMPARE(f.calls("unlock"), 1);
    f.panel.end_session();
    QTRY_COMPARE(f.calls("lock"), 1);  // late unused grant was revoked
    QVERIFY(!f.session());
    QCOMPARE(f.calls("query"), 0);
  }

  void externalSessionEndAndTargetChangesClearSession() {
    Fixture f;
    f.delay("watch", 250);
    f.unlock();
    QTRY_VERIFY(f.session());
    QTRY_VERIFY(!f.session());
    f.delay("watch", 30000);
    f.unlock();
    QTRY_VERIFY(f.session());
    QSignalSpy changes(&f.api, &ApiClient::target_changed);
    QVERIFY(f.api.set_base_url(f.api.base_url().origin));
    QCOMPARE(changes.size(), 0);
    QVERIFY(f.session());
    QVERIFY(f.api.set_base_url("http://127.0.0.1:1"));
    QCOMPARE(changes.size(), 1);
    QVERIFY(!f.session());
  }

  void idleSessionIsNeverClosedByATimer() {
    Fixture f;
    f.unlock();
    QTRY_VERIFY(f.session());
    QTest::qWait(1500);
    QVERIFY(f.session());
    QCOMPARE(f.calls("lock"), 0);
    QVERIFY(!f.panel.findChild<QLabel*>("catalogStatus")->text().contains("xpired"));
  }

  void serverErrorOnOneRequestKeepsTheSessionOpen() {
    Fixture f;
    f.reply("unlock", R"({"mode":"personal","lease":"personal-lease"})");
    f.unlock();
    QTRY_VERIFY(f.session());
    auto* add = f.panel.findChild<QPushButton*>("catalogAddReference");
    QVERIFY(add);
    f.origin.reply("POST " + base + "query", 503, R"({"error":"catalog unavailable"})");
    const auto previous = f.calls("query");
    add->click();
    auto* prompt = f.panel.findChild<QInputDialog*>();
    QVERIFY(prompt);
    prompt->setTextValue("Rejected reference");
    prompt->accept();
    QTRY_VERIFY(f.calls("query") > previous);
    QTest::qWait(200);
    QVERIFY(f.session());
    QCOMPARE(f.calls("lock"), 0);
    QVERIFY(!f.panel.findChild<QLabel*>("catalogStatus")->text().contains("unavailable"));
  }

  void privateLaunchIsPinnedAndPersonalReferencesCanBeAdded() {
    Fixture f;
    qputenv("RP_CATALOG_SESSION_ORIGIN", "http://127.0.0.1:1");
    f.unlock();
    QCOMPARE(f.calls("unlock"), 0);
    QVERIFY(f.panel.findChild<QLabel*>("catalogStatus")->text().contains("local launcher"));
    qputenv("RP_CATALOG_SESSION_ORIGIN", QByteArray::fromStdString(f.api.base_url().origin));
    f.reply("unlock", R"({"mode":"personal","lease":"personal-lease"})");
    f.unlock();
    QTRY_VERIFY(f.session());
    QVERIFY(f.panel.findChild<QLabel*>("catalogStatus")->text().contains("Personal catalog"));
    auto* add = f.panel.findChild<QPushButton*>("catalogAddReference");
    QVERIFY(add);
    add->click();
    auto* prompt = f.panel.findChild<QInputDialog*>();
    QVERIFY(prompt);
    const auto previous = f.calls("query");
    prompt->setTextValue("Fixture reference");
    prompt->accept();
    QTRY_VERIFY(f.calls("query") > previous);
    f.panel.end_session();
    QVERIFY(!f.panel.findChild<QInputDialog*>());
  }
};

QTEST_MAIN(PrivateCatalogTest)
#include "private_catalog_gui_test.moc"
