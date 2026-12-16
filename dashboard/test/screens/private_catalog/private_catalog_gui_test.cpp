#include "../ca_tasks/fake_control.hpp"
#include "screens/private_catalog/library_associations.hpp"
#include "screens/private_catalog/library_editor.hpp"
#include "screens/private_catalog/library_grid.hpp"
#include "screens/private_catalog/library_viewer.hpp"
#include "screens/private_catalog/library_page.hpp"
#include "screens/private_catalog/private_catalog_discovery.hpp"
#include "screens/private_catalog/private_catalog_screen.hpp"
#include "screens/private_catalog/private_catalog_workspace.hpp"

#include <QBuffer>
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
#include <QStandardPaths>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryFile>
#include <QtTest>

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
    QVERIFY(shown->pixmap().isNull());
    pending[1](png(47));
    QCOMPARE(shown->pixmap().width(), 47);  // small images are not upscaled
    QVERIFY(viewer->windowTitle().startsWith("Third [100%]"));
    QVERIFY(viewer->windowTitle().endsWith("(3/3)"));
    viewer->findChild<QPushButton*>("libraryViewerNext")->click();
    QCOMPARE(asked.last(), "a");
    pending[2](ApiResponse{});
    QCOMPARE(shown->text(), "Preview unavailable");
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
