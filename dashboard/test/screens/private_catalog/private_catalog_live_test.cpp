#include "screens/private_catalog/library_editor.hpp"
#include "screens/private_catalog/library_mal.hpp"
#include <QCompleter>
#include <QSpinBox>
#include "core/theme.hpp"
#include "screens/private_catalog/private_catalog_screen.hpp"

#include <QApplication>
#include <QContextMenuEvent>
#include <QDialogButtonBox>
#include <QMenu>
#include <QPlainTextEdit>
#include <QCheckBox>
#include <QComboBox>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QTableWidget>
#include <QTemporaryDir>
#include <QSplitter>
#include <QFile>
#include <QFileDialog>
#include <QMessageBox>
#include <QProcess>
#include <QDoubleSpinBox>
#include <QStandardPaths>
#include <QTabWidget>
#include <QtTest>

using namespace rp::dashboard;

class CatalogPilotTest : public QObject {
  Q_OBJECT

 private slots:
  void coverPickerUsesDraftAssociations() {
    QJsonArray refs, characterRefs;
    QSet<QString> expected;
    for (int i = 0; i < 43; ++i) {
      const auto id = QString("ref-%1").arg(i);
      refs.append(QJsonObject{{"ref_id", id}, {"label", id}, {"tier", i < 34 ? "T1" : "T2"}});
      characterRefs.append(id);
      expected.insert(id);
    }
    refs.append(QJsonObject{{"ref_id", "direct"}});
    refs.append(QJsonObject{{"ref_id", "unrelated"}});
    const QJsonObject character{{"kind", "character"}, {"id", "guide"}, {"name", "Guide"},
                                {"refs", characterRefs}, {"links", QJsonArray{"series"}}};
    const QJsonObject source{{"kind", "source"}, {"id", "series"}, {"name", "Series"},
                             {"refs", QJsonArray{"direct"}}};
    const QJsonArray listings{source, character};
    auto checkCover = [&](private_catalog::LibraryEditor& editor) {
      editor.findChild<QPushButton*>("libraryCover")->click();
      auto* choices = editor.findChild<QListWidget*>("libraryChoices");
      QVERIFY(choices);
      QCOMPARE(choices->count(), expected.size());
      QSet<QString> actual;
      for (int i = 0; i < choices->count(); ++i)
        actual.insert(choices->item(i)->data(Qt::UserRole).toString());
      QCOMPARE(actual, expected);
      choices->window()->close();
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    };
    private_catalog::LibraryEditor person("character", nullptr);
    person.setEntry(character, listings, refs);
    for (const auto& status : {"Active", "Concept", "Reference"}) {
      person.findChild<QComboBox*>("libraryStatus")->setCurrentText(status);
      checkCover(person);
    }

    private_catalog::LibraryEditor series("source", nullptr);
    series.setEntry(source, listings, refs);
    series.findChild<QPushButton*>("libraryLinks")->click();
    auto* links = series.findChild<QListWidget*>("libraryChoices");
    QCOMPARE(links->count(), 1);
    links->item(0)->setCheckState(Qt::Checked);
    series.findChild<QDialog*>("libraryPicker")->accept();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    expected.insert("direct");
    checkCover(series);

    series.setEntry({}, listings, refs);
    expected.clear();
    checkCover(series);
  }

  void libraryListings() {
    ApiClient api(qEnvironmentVariable("CA_HOME").toStdString());
    private_catalog::PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.setStyleSheet(QString::fromStdString(stylesheet_for_theme("obsidian")));
    panel.resize(1580, 1050);
    panel.show();
    panel.consider_auto_unlock();
    QTRY_VERIFY(panel.findChild<QWidget*>("sourceGrid"));
    auto* tabs = panel.findChild<QTabWidget*>("libraryTabs");
    auto* sources = panel.findChild<QWidget*>("sourceGrid");
    auto* characters = panel.findChild<QWidget*>("characterGrid");
    auto* gallery = panel.findChild<QWidget*>("galleryGrid");
    auto* editor = panel.findChild<QWidget*>("sourceEditor");
    auto* other = panel.findChild<QWidget*>("characterEditor");
    auto* sourceName = editor->findChild<QLineEdit*>("libraryName");
    const auto dark = sourceName->palette().color(QPalette::Base);
    panel.setStyleSheet(QString::fromStdString(stylesheet_for_theme("parchment")));
    QVERIFY(sourceName->palette().color(QPalette::Base) != dark);
    panel.setStyleSheet(QString::fromStdString(stylesheet_for_theme("obsidian")));
    QTRY_COMPARE(sourceName->text(), "Amber Archive");
    auto capture = [&panel](const QString& name) {
      const auto root = qEnvironmentVariable("RP_SYNTHETIC_LIBRARY_SHOTS");
      if (!root.isEmpty()) QVERIFY(panel.grab().save(root + "/" + name + ".png"));
    };
    auto multipleColumns = [](QWidget* grid) {
      QSet<int> columns;
      for (auto* item : grid->findChildren<QPushButton*>("libraryCard"))
        if (item->isVisible()) columns.insert(item->x());
      return columns.size() > 1;
    };
    auto filled = [](QWidget* grid) {
      int count = 0;
      for (auto* image : grid->findChildren<QLabel*>("libraryCover"))
        if (image->isVisible() && !image->pixmap().isNull()) ++count;
      return count;
    };
    QTRY_VERIFY(multipleColumns(sources));
    QTRY_COMPARE(filled(sources), 9);
    auto* portrait = editor->findChild<QLabel*>("libraryPortrait");
    QVERIFY(portrait);
    QTRY_VERIFY(portrait->pixmap().width() > 0);
    capture("sources");
    auto* search = sources->findChild<QLineEdit*>("librarySearch");
    search->setText("Amber Archive");
    QTRY_COMPARE(sources->findChildren<QPushButton*>("libraryCard").size(), 1);
    auto* card = sources->findChild<QPushButton*>("libraryCard");
    for (int action = 0; action < 3; ++action) {
      if (action == 0) {
        card->findChild<QPushButton*>("libraryReferences")->click();
      } else if (action == 1) {
        // Off the cover: the cover opens the image viewer instead.
        QTest::mouseDClick(card, Qt::LeftButton, {},
                           card->findChild<QLabel*>("libraryName")->geometry().center());
      } else {
        const auto point = card->rect().center();
        QContextMenuEvent event(QContextMenuEvent::Mouse, point, card->mapToGlobal(point));
        QApplication::sendEvent(card, &event);
        auto* menu = card->findChild<QMenu*>("libraryMenu");
        QVERIFY(menu);
        menu->findChild<QAction*>("libraryViewReferences")->trigger();
        menu->close();
      }
      QTRY_VERIFY(gallery->isVisible());
      if (action == 0) {
        panel.resize(1030, 800);
        QTRY_COMPARE(filled(gallery), 6);
        const auto tiles = gallery->findChildren<QPushButton*>("libraryThumbnail");
        QSet<int> rows;
        for (auto* tile : tiles) rows.insert(tile->y());
        QVERIFY(rows.size() > 1);
        capture("gallery");
        QTest::mouseDClick(tiles.first(), Qt::LeftButton);
        QTRY_VERIFY(panel.findChild<QLabel*>("libraryViewerImage"));
        auto* preview = panel.findChild<QLabel*>("libraryViewerImage");
        QTRY_VERIFY(!preview->pixmap().isNull());
        const auto root = qEnvironmentVariable("RP_SYNTHETIC_LIBRARY_SHOTS");
        if (!root.isEmpty()) QVERIFY(preview->window()->grab().save(root + "/preview.png"));
        preview->window()->close();
        QTRY_VERIFY(!panel.findChild<QLabel*>("libraryViewerImage"));
        gallery->findChild<QLineEdit*>("librarySearch")->setText("Amber");
        QTRY_COMPARE(gallery->findChildren<QPushButton*>("libraryThumbnail").size(), 1);
        panel.resize(1580, 1050);
      }
      gallery->parentWidget()->findChild<QPushButton*>("libraryBack")->click();
      QTRY_VERIFY(sources->isVisible());
    }
    search->clear();
    auto link = [](QWidget* form, const QString& name, Qt::CheckState state) {
      form->findChild<QPushButton*>("libraryLinks")->click();
      auto* choices = form->findChild<QListWidget*>("libraryChoices");
      QVERIFY(choices);
      const auto items = choices->findItems(name, Qt::MatchExactly);
      QCOMPARE(items.size(), 1);
      items.first()->setCheckState(state);
      form->findChild<QDialogButtonBox*>("libraryConfirm")->button(QDialogButtonBox::Ok)->click();
      form->findChild<QPushButton*>("librarySave")->click();
    };
    auto* draft = other->findChild<QPlainTextEdit*>("libraryNotes");
    draft->setPlainText("Unsaved synthetic draft");
    link(editor, "Willow Scout", Qt::Checked);
    QTRY_VERIFY(editor->isEnabled());
    tabs->setCurrentIndex(1);
    QTRY_VERIFY(multipleColumns(characters));
    QTRY_COMPARE(filled(characters), 9);
    QCOMPARE(draft->toPlainText(), "Unsaved synthetic draft");
    draft->clear();
    capture("characters");
    characters->findChild<QLineEdit*>("librarySearch")->setText("Willow Scout");
    QTRY_COMPARE(characters->findChildren<QPushButton*>("libraryCard").size(), 1);
    characters->findChild<QPushButton*>("libraryCard")->click();
    QTRY_VERIFY(other->findChild<QPlainTextEdit*>("libraryAssociated")->toPlainText().contains("Amber Archive"));
    link(other, "Amber Archive", Qt::Unchecked);
    QTRY_VERIFY(other->isEnabled());
    tabs->setCurrentIndex(0);
    QTRY_VERIFY(!editor->findChild<QPlainTextEdit*>("libraryAssociated")->toPlainText().contains("Willow Scout"));
    auto create = [&](int index, QWidget* grid, QWidget* form, const QString& title) {
      tabs->setCurrentIndex(index);
      auto* splitter = qobject_cast<QSplitter*>(form->parentWidget());
      QVERIFY(splitter);
      splitter->setSizes({1000, 0});
      auto* field = form->findChild<QLineEdit*>("libraryName");
      auto* save = form->findChild<QPushButton*>("librarySave");
      auto* banner = form->findChild<QLabel*>("libraryNewEntry");
      grid->findChild<QPushButton*>("libraryAdd")->click();
      QTRY_VERIFY(banner->isVisible());
      QCOMPARE(panel.focusWidget(), field);
      QVERIFY(splitter->sizes().last() > 0);
      QVERIFY(field->text().isEmpty() && !save->isEnabled());
      field->setText(title);
      QVERIFY(save->isEnabled());
      save->click();
      QTRY_VERIFY(!banner->isVisible() && form->isEnabled());
      QCOMPARE(field->text(), title);
      QVERIFY(form->findChild<QPushButton*>("libraryDelete")->isEnabled());
      QVERIFY(grid->findChild<QLineEdit*>("librarySearch")->text().isEmpty());
    };
    create(1, characters, other, "Cloud Reader");
    auto* status = other->findChild<QComboBox*>("libraryStatus");
    auto* filter = characters->findChild<QComboBox*>("libraryStatus");
    QVERIFY(status && filter);
    QCOMPARE(status->currentText(), "Concept");
    QVERIFY(filter->findData("Active") > 0 && filter->findData("Reference") > 0);
    filter->setCurrentIndex(filter->findData("Concept"));
    QTRY_COMPARE(characters->findChildren<QPushButton*>("libraryCard").size(), 1);
    status->setCurrentIndex(status->findText("Reference"));
    other->findChild<QLineEdit*>("libraryStatusReason")->setText("Kit agreed");
    for (auto answer : {QMessageBox::Cancel, QMessageBox::Yes}) {
      other->findChild<QPushButton*>("librarySave")->click();
      auto* confirm = other->findChild<QMessageBox*>("libraryReferenceConfirm");
      QVERIFY(confirm);
      QCOMPARE(confirm->defaultButton(), confirm->button(QMessageBox::Cancel));
      confirm->button(answer)->click();
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      if (answer == QMessageBox::Cancel)
        QCOMPARE(characters->findChildren<QPushButton*>("libraryCard").size(), 1);
    }
    QTRY_VERIFY(other->isEnabled());
    QTRY_VERIFY(characters->findChildren<QPushButton*>("libraryCard").isEmpty());
    filter->setCurrentIndex(filter->findData("Reference"));
    QTRY_COMPARE(characters->findChildren<QPushButton*>("libraryCard").size(), 1);
    characters->findChild<QPushButton*>("libraryCard")->click();
    QCOMPARE(status->currentText(), "Reference");
    QVERIFY(other->findChild<QPlainTextEdit*>("libraryStatusHistory")->toPlainText().contains("Kit agreed"));
    filter->setCurrentIndex(0);
    create(0, sources, editor, "Cloud Garden");

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    for (const auto* name : {"Cloud Garden - 01.mp4", "Sky Rail - 10 [test].mkv",
                             "Sky Rail - 02.mp4", "Ignore - 01.txt",
                             "Twin - 01.mkv", "Twin - 01.mp4"}) {
      QFile file(directory.filePath(name));
      QVERIFY(file.open(QIODevice::WriteOnly));
    }
    sources->findChild<QPushButton*>("libraryImport")->click();
    auto* dialog = panel.findChild<QDialog*>("libraryImportDialog");
    QVERIFY(dialog);
    dialog->findChild<QLineEdit*>("importPath")->setText(directory.path());
    dialog->findChild<QPushButton*>("importScan")->click();
    auto* table = dialog->findChild<QTableWidget*>("importSeries");
    QTRY_COMPARE(table->rowCount(), 3);
    QVERIFY(!table->alternatingRowColors());
    int selected = 0;
    for (int i = 0; i < table->rowCount(); ++i)
      if (table->item(i, 0)->checkState() == Qt::Checked) ++selected;
    QCOMPARE(selected, 1);
    dialog->findChild<QPushButton*>("importNone")->click();
    QVERIFY(!dialog->findChild<QPushButton*>("importSubmit")->isEnabled());
    dialog->findChild<QPushButton*>("importAll")->click();
    QVERIFY(dialog->findChild<QPushButton*>("importSubmit")->isEnabled());
    auto* importType = dialog->findChild<QComboBox*>("importType");
    QVERIFY(importType->findText("Game") >= 0);
    importType->setCurrentText("Doujinshi");
    dialog->findChild<QLineEdit*>("importGenres")->setText("Adventure, Travel");
    const auto root = qEnvironmentVariable("RP_SYNTHETIC_LIBRARY_SHOTS");
    if (!root.isEmpty()) QVERIFY(dialog->grab().save(root + "/import.png"));
    dialog->findChild<QPushButton*>("importSubmit")->click();
    QTRY_COMPARE(sourceName->text(), "Sky Rail");
    QCOMPARE(editor->findChild<QComboBox*>("libraryType")->currentText(), "Doujinshi");
    auto* episodes = editor->findChild<QListWidget*>("libraryEpisodes");
    QCOMPARE(episodes->count(), 2);
    QCOMPARE(editor->findChild<QLineEdit*>("libraryLocalFile")->text(), directory.filePath("Sky Rail - 02.mp4"));
    QCOMPARE(episodes->item(0)->data(Qt::UserRole).toString(), directory.filePath("Sky Rail - 02.mp4"));
    QVERIFY(episodes->item(1)->text().startsWith("#10 "));
    editor->findChild<QPlainTextEdit*>("libraryNotes")->setPlainText("Updated after import");
    editor->findChild<QPushButton*>("librarySave")->click();
    QTRY_VERIFY(editor->isEnabled());
    QCOMPARE(episodes->count(), 2);
    capture("imported-source");
    auto saveCover = [&] {
      editor->findChild<QPushButton*>("librarySave")->click();
      QTRY_VERIFY(editor->isEnabled());
      QTRY_VERIFY(!editor->findChild<QLabel*>("libraryPortrait")->pixmap().isNull());
    };
    editor->findChild<QPushButton*>("libraryImages")->click();
    auto* selection = editor->findChild<QDialog*>("libraryPicker");
    QVERIFY(selection);
    auto* images = selection->findChild<QListWidget*>("libraryChoices");
    QVERIFY(images && images->count() > 0);
    images->item(0)->setCheckState(Qt::Checked);
    selection->accept();
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    editor->findChild<QPushButton*>("libraryCover")->click();
    auto* picker = editor->findChild<QDialog*>("libraryPicker");
    QVERIFY(picker);
    picker->findChild<QListWidget*>("libraryChoices")->setCurrentRow(0);
    QTRY_VERIFY(!picker->findChild<QLabel*>("libraryReferenceCoverPreview")->pixmap().isNull());
    picker->accept();
    saveCover();

    QImage local(480, 360, QImage::Format_RGB32);
    local.fill(Qt::green);
    const auto path = directory.filePath("Cover.png");
    QVERIFY(local.save(path));
    editor->findChild<QPushButton*>("libraryCoverFile")->click();
    auto* files = editor->findChild<QFileDialog*>("libraryFilePicker");
    QVERIFY(files);
    files->setDirectory(directory.path());
    files->selectFile("Cover.png");
    static_cast<QDialog*>(files)->accept();
    QTRY_VERIFY(!files->isVisible());
    saveCover();
    auto color = [editor] {
      return editor->findChild<QLabel*>("libraryPortrait")->pixmap().toImage().pixelColor(30, 30);
    };
    QVERIFY(color().green() > 240 && color().red() < 15);
    if (!QStandardPaths::findExecutable("ffmpeg").isEmpty()) {
      const auto video = directory.filePath("Sky Rail - 02.mp4");
      QCOMPARE(QProcess::execute("ffmpeg", {"-loglevel", "error", "-y", "-f", "lavfi", "-i",
          "color=c=red:s=320x200:d=2", "-c:v", "mpeg4", video}), 0);
      editor->findChild<QPushButton*>("libraryFrame")->click();
      auto* frame = editor->findChild<QDialog*>("libraryFrameDialog");
      QVERIFY(frame);
      QCOMPARE(frame->findChild<QComboBox*>("frameVideo")->count(), 2);
      frame->findChild<QDoubleSpinBox*>("frameTime")->setValue(0.5);
      frame->findChild<QPushButton*>("framePreview")->click();
      auto* use = frame->findChild<QPushButton*>("frameUse");
      QTRY_VERIFY(use->isEnabled());
      if (!root.isEmpty()) QVERIFY(frame->grab().save(root + "/frame.png"));
      use->click();
      saveCover();
      QVERIFY(color().red() > 240 && color().green() < 15);
    }
    auto* notes = editor->findChild<QPlainTextEdit*>("libraryNotes");
    notes->setPlainText("Keep this draft");
    search->setText("Cloud Garden");
    QTRY_COMPARE(sources->findChildren<QPushButton*>("libraryCard").size(), 1);
    auto* target = sources->findChild<QPushButton*>("libraryCard");
    for (auto answer : {QMessageBox::Cancel, QMessageBox::Yes}) {
      const auto point = target->rect().center();
      QContextMenuEvent event(QContextMenuEvent::Mouse, point, target->mapToGlobal(point));
      QApplication::sendEvent(target, &event);
      auto* menu = target->findChild<QMenu*>("libraryMenu");
      QVERIFY(menu);
      menu->findChild<QAction*>("libraryDeleteEntry")->trigger();
      menu->close();
      auto* box = panel.findChild<QMessageBox*>("libraryDeleteConfirm");
      QVERIFY(box && box->text().contains("Cloud Garden"));
      box->button(answer)->click();
      QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
      if (answer == QMessageBox::Cancel) QVERIFY(target->isVisible());
    }
    QTRY_VERIFY(sources->findChildren<QPushButton*>("libraryCard").isEmpty());
    QCOMPARE(notes->toPlainText(), "Keep this draft");
    QCOMPARE(sourceName->text(), "Sky Rail");
    editor->findChild<QPushButton*>("libraryClearCover")->click();
    editor->findChild<QPushButton*>("librarySave")->click();
    QTRY_VERIFY(editor->isEnabled());
    QVERIFY(editor->findChild<QLabel*>("libraryPortrait")->pixmap().isNull());
    panel.end_session();
    QVERIFY(!panel.findChild<QWidget*>("libraryTabs"));
  }

  void libraryMetadata() {
    ApiClient api(qEnvironmentVariable("CA_HOME").toStdString());
    private_catalog::PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.setStyleSheet(QString::fromStdString(stylesheet_for_theme("obsidian")));
    panel.resize(1280, 900);
    panel.show();
    panel.consider_auto_unlock();
    QTRY_VERIFY(panel.findChild<QWidget*>("sourceGrid"));
    auto* tabs = panel.findChild<QTabWidget*>("libraryTabs");
    auto* sources = panel.findChild<QWidget*>("sourceGrid");
    auto* editor = static_cast<private_catalog::LibraryEditor*>(panel.findChild<QWidget*>("sourceEditor"));
    auto* title = editor->findChild<QLineEdit*>("libraryName");
    QTRY_VERIFY(!title->text().isEmpty());

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QDir root(directory.path());
    QVERIFY(root.mkpath("Summer_Station/Ignore_Me"));
    QVERIFY(root.mkdir("Summer Station"));
    QVERIFY(root.mkdir("Amber_Archive"));
    sources->findChild<QPushButton*>("libraryImport")->click();
    auto* dialog = panel.findChild<QDialog*>("libraryImportDialog");
    auto* mode = dialog->findChild<QComboBox*>("importMode");
    dialog->findChild<QLineEdit*>("importPath")->setText(directory.path());
    mode->setCurrentIndex(1);
    auto* scan = dialog->findChild<QPushButton*>("importScan");
    scan->click();
    auto* rows = dialog->findChild<QTableWidget*>("importSeries");
    QCOMPARE(rows->rowCount(), 2);
    QCOMPARE(rows->item(0, 0)->text(), "Amber Archive");
    QCOMPARE(rows->item(0, 0)->checkState(), Qt::Unchecked);
    QCOMPARE(rows->item(1, 0)->text(), "Summer Station");
    mode->setCurrentIndex(0);
    QCOMPARE(rows->rowCount(), 0);
    mode->setCurrentIndex(1);
    scan->click();
    dialog->findChild<QPushButton*>("importSubmit")->click();
    QTRY_COMPARE(title->text(), "Summer Station");
    QCOMPARE(editor->findChild<QListWidget*>("libraryEpisodes")->count(), 0);

    editor->findChild<QPushButton*>("libraryMal")->click();
    auto* picker = editor->findChild<QDialog*>("libraryMalDialog");
    QVERIFY(picker);
    QCOMPARE(picker->findChild<QLineEdit*>("malQuery")->text(), title->text());
    picker->reject();
    const QJsonObject item{{"mal_id", 123}, {"title", title->text()}, {"year", 2024},
        {"score", 8.25}, {"episodes", 12}, {"chapters", 42}, {"status", "Finished Airing"},
        {"synopsis", "A synthetic series."}, {"genres", QJsonArray{QJsonObject{{"name", "Travel"}}}},
        {"studios", QJsonArray{QJsonObject{{"name", "Willow Scout"}}}}};
    QCOMPARE(private_catalog::malDetails(item, true)["total"].toInt(), 42);
    editor->applyMal(private_catalog::malDetails(item, false), {});
    QCOMPARE(editor->findChild<QSpinBox*>("libraryTotal")->value(), 12);
    QCOMPARE(editor->findChild<QPlainTextEdit*>("libraryAssociated")->toPlainText(), "Willow Scout");
    editor->findChild<QPushButton*>("librarySave")->click();
    QTRY_VERIFY(editor->isEnabled());
    QCOMPARE(editor->findChild<QLineEdit*>("libraryMalUrl")->text(), "https://myanimelist.net/anime/123");
    QCOMPARE(editor->findChild<QDoubleSpinBox*>("libraryScore")->value(), 8.25);
    auto* notes = editor->findChild<QPlainTextEdit*>("libraryNotes");
    notes->setPlainText("Unsaved draft");

    tabs->setCurrentIndex(2);
    panel.findChild<QLineEdit*>("libraryNewCategory")->setText("Seasons");
    panel.findChild<QPushButton*>("libraryAddCategory")->click();
    QTRY_COMPARE(panel.findChild<QComboBox*>("libraryTagTarget")->currentText(), "Seasons");
    panel.findChild<QLineEdit*>("libraryNewTag")->setText("Spring");
    panel.findChild<QPushButton*>("libraryCreateTag")->click();
    QTRY_VERIFY(editor->isEnabled());
    panel.findChild<QLineEdit*>("libraryTagSearch")->setText("Spring");
    auto* tags = panel.findChild<QTableWidget*>("libraryTagTable");
    QVERIFY(!tags->alternatingRowColors());
    QVERIFY(!panel.findChild<QTableWidget*>("libraryTagMatches")->alternatingRowColors());
    QCOMPARE(tags->rowCount(), 1);
    QCOMPARE(tags->item(0, 1)->text(), "Seasons");
    QCOMPARE(notes->toPlainText(), "Unsaved draft");
    editor->findChild<QComboBox*>("libraryCategory")->setCurrentText("Seasons");
    QCOMPARE(editor->findChild<QLineEdit*>("libraryTag")->completer()->model()->rowCount(), 1);
    panel.findChild<QLineEdit*>("libraryTagSearch")->clear();
    const auto shots = qEnvironmentVariable("RP_SYNTHETIC_LIBRARY_SHOTS");
    if (!shots.isEmpty()) QVERIFY(panel.grab().save(shots + "/tags.png"));

    tabs->setCurrentIndex(1);
    auto* character = panel.findChild<QWidget*>("characterEditor");
    const auto first = character->findChild<QLineEdit*>("libraryName")->text();
    character->findChild<QPushButton*>("libraryEntityLinks")->click();
    auto* choices = character->findChild<QListWidget*>("libraryChoices");
    QVERIFY(choices && choices->count() > 0);
    QVERIFY(choices->findItems(first, Qt::MatchExactly).isEmpty());
    const auto peer = choices->item(0)->text();
    choices->item(0)->setCheckState(Qt::Checked);
    character->findChild<QDialogButtonBox*>("libraryConfirm")->button(QDialogButtonBox::Ok)->click();
    character->findChild<QPushButton*>("librarySave")->click();
    QTRY_VERIFY(character->isEnabled());
    auto* grid = panel.findChild<QWidget*>("characterGrid");
    grid->findChild<QLineEdit*>("librarySearch")->setText(peer);
    QTRY_COMPARE(grid->findChildren<QPushButton*>("libraryCard").size(), 1);
    grid->findChild<QPushButton*>("libraryCard")->click();
    QTRY_COMPARE(character->findChild<QPlainTextEdit*>("libraryLinkedEntities")->toPlainText(), first);
    panel.end_session();
  }

  void resetListings() {
    ApiClient api(qEnvironmentVariable("CA_HOME").toStdString());
    private_catalog::PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.setStyleSheet(QString::fromStdString(stylesheet_for_theme("obsidian")));
    panel.resize(1580, 1050);
    panel.show();
    panel.consider_auto_unlock();
    QTRY_VERIFY(panel.findChild<QWidget*>("sourceGrid"));
    auto* tabs = panel.findChild<QTabWidget*>("libraryTabs");
    auto* sources = panel.findChild<QWidget*>("sourceGrid");
    auto* characters = panel.findChild<QWidget*>("characterGrid");
    auto* editor = panel.findChild<QWidget*>("sourceEditor");
    auto* type = editor->findChild<QComboBox*>("libraryType");
    auto* filter = sources->findChild<QComboBox*>("libraryType");
    auto* reset = sources->findChild<QPushButton*>("libraryReset");
    auto* other = characters->findChild<QPushButton*>("libraryReset");
    QTRY_VERIFY(reset->isEnabled());
    const int total = sources->findChild<QLabel*>("libraryStats")->text().section(' ', 0, 0).toInt();
    QVERIFY(total > 1);
    QVERIFY(editor->findChild<QComboBox*>("libraryCategory")->findText("Other") >= 0);
    auto* categories = panel.findChild<QWidget*>("characterEditor")->findChild<QComboBox*>("libraryCategory");
    QVERIFY(categories->findText("Other") >= 0);
    QVERIFY(categories->findText("Personality") >= 0);
    QCOMPARE(categories->findText("Character"), -1);
    QVERIFY(filter->findData("doujinshi") >= 0);
    type->setCurrentText("Game");
    editor->findChild<QPushButton*>("librarySave")->click();
    QTRY_VERIFY(editor->isEnabled());
    QCOMPARE(type->currentData().toString(), "game");
    filter->setCurrentIndex(filter->findData("game"));
    QTRY_COMPARE(sources->findChildren<QPushButton*>("libraryCard").size(), 1);
    auto* draft = panel.findChild<QWidget*>("characterEditor")->findChild<QPlainTextEdit*>("libraryNotes");
    draft->setPlainText("Keep my other tab");
    auto prompt = [&panel](QPushButton* button) {
      button->click();
      return panel.findChild<QMessageBox*>("libraryResetConfirm");
    };
    auto* box = prompt(reset);
    QVERIFY(box);
    QCOMPARE(box->defaultButton(), box->button(QMessageBox::Cancel));
    QVERIFY(box->informativeText().contains(QString("All %1 entries in Sources").arg(total)));
    const auto root = qEnvironmentVariable("RP_SYNTHETIC_LIBRARY_SHOTS");
    if (!root.isEmpty()) QVERIFY(box->grab().save(root + "/reset.png"));
    QTest::keyClick(box, Qt::Key_Escape);
    QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
    QCOMPARE(filter->currentData().toString(), "game");
    QVERIFY(reset->isEnabled());
    box = prompt(reset);
    QVERIFY(box);
    box->findChild<QPushButton*>("libraryBackupReset")->click();
    QTRY_VERIFY(editor->isEnabled() && !reset->isEnabled());
    QVERIFY(panel.findChild<QLabel*>("catalogNotice")->text().contains("synthetic-memory"));
    QCOMPARE(filter->currentIndex(), 0);
    QVERIFY(sources->findChildren<QPushButton*>("libraryCard").isEmpty());
    QVERIFY(editor->findChild<QLineEdit*>("libraryName")->text().isEmpty());
    QCOMPARE(draft->toPlainText(), "Keep my other tab");
    tabs->setCurrentIndex(1);
    QVERIFY(other->isEnabled());
    box = prompt(other);
    QVERIFY(box && box->informativeText().contains("Unsaved changes"));
    box->findChild<QPushButton*>("libraryDeleteAll")->click();
    QTRY_VERIFY(characters->isEnabled() && !other->isEnabled());
    QVERIFY(draft->toPlainText().isEmpty());
    QVERIFY(!panel.findChild<QLabel*>("catalogNotice")->text().contains("Backup saved"));
    characters->findChild<QPushButton*>("libraryAdd")->click();
    QVERIFY(panel.findChild<QWidget*>("characterEditor")->findChild<QLabel*>("libraryNewEntry")->isVisible());
    panel.end_session();
  }

  void reviewQueuePreservesDraftsUntilRelock() {
    ApiClient api(qEnvironmentVariable("CA_HOME").toStdString());
    private_catalog::PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.resize(900, 620);
    panel.show();
    auto unlock_card = [&panel] {
      panel.consider_auto_unlock();
      QTRY_VERIFY(panel.findChild<QWidget*>("catalogSession"));
      panel.findChild<QTabWidget*>("catalogPages")->setCurrentIndex(1);
      auto* cards = panel.findChild<QComboBox*>("catalogCards");
      QTRY_VERIFY(cards->findData("pilot.reed") >= 0);
      cards->setCurrentIndex(cards->findData("pilot.reed"));
      QTRY_VERIFY(panel.findChild<QComboBox*>("catalogDonorRef")->isEnabled());
      // The first card may finish loading before Reed. Compare the same pair on both unlocks.
      auto* compare = panel.findChild<QComboBox*>("catalogCompareCard");
      QVERIFY(compare->findData("pilot.indigo") >= 0);
      compare->setCurrentIndex(compare->findData("pilot.indigo"));
    };
    unlock_card();
    QVERIFY(!QTest::currentTestFailed());
    auto* tabs = panel.findChild<QTabWidget*>("catalogCardPages");
    auto* donor = panel.findChild<QComboBox*>("catalogDonorRef");
    auto* attribution = panel.findChild<QLineEdit*>("catalogAttribution");
    auto* reason = panel.findChild<QLineEdit*>("catalogReason");
    auto* distinction = panel.findChild<QLineEdit*>("catalogDistinction");
    auto* decision = panel.findChild<QComboBox*>("catalogDecision");
    const auto original_ref = donor->currentData().toString();
    const auto saved_reason = reason->text();
    const auto saved_pair = distinction->text();
    const auto saved_attribution = attribution->text();
    reason->setText("Pending decision note");
    distinction->setText("Unpublished difference");
    attribution->setText("Edited palette");
    panel.findChild<QPushButton*>("catalogSaveDonor")->click();
    QTRY_VERIFY(donor->isEnabled());
    QCOMPARE(reason->text(), "Pending decision note");
    QCOMPARE(distinction->text(), "Unpublished difference");
    QVERIFY(!panel.findChild<QPushButton*>("catalogRevertDonor")->isEnabled());

    tabs->setCurrentIndex(2);
    QPointer<QTableWidget> queue = panel.findChild<QTableWidget*>("catalogQueueRows");
    QPointer<QLabel> totals = panel.findChild<QLabel*>("catalogQueueTotals");
    QPointer<QComboBox> filter = panel.findChild<QComboBox*>("catalogQueueFilter");
    auto* open = panel.findChild<QPushButton*>("catalogQueueOpen");
    QVERIFY(queue && totals && filter && open && open->isVisible());
    QCOMPARE(queue->rowCount(), 6);
    QVERIFY(totals->text().contains("2 passed"));
    filter->setCurrentIndex(filter->findData(QString{}));
    QCOMPARE(queue->rowCount(), 0);
    QVERIFY(!open->isEnabled());
    for (const auto* key : {"accept", "hold", "pass"}) {
      filter->setCurrentIndex(filter->findData(key));
      QCOMPARE(queue->rowCount(), 2);
      QCOMPARE(queue->item(0, 1)->text(), filter->currentText());
    }
    const auto passed = queue->item(0, 0)->data(Qt::UserRole).toString();
    const auto prior_reason = queue->item(0, 2)->text();
    QCOMPARE(donor->findData(passed), -1);
    open->click();
    QCOMPARE(tabs->currentIndex(), 0);
    QCOMPARE(donor->currentData().toString(), passed);
    QCOMPARE(reason->text(), prior_reason);
    QCOMPARE(decision->currentData().toString(), "pass");
    panel.findChild<QPushButton*>("catalogClearDecision")->click();
    QTRY_VERIFY(donor->isEnabled());
    QCOMPARE(queue->rowCount(), 1);
    filter->setCurrentIndex(filter->findData(QString{}));
    QCOMPARE(queue->rowCount(), 1);
    QCOMPARE(queue->item(0, 0)->data(Qt::UserRole).toString(), passed);
    QVERIFY(queue->item(0, 2)->text().isEmpty());
    decision->setCurrentIndex(decision->findData("pass"));
    reason->setText(prior_reason);
    panel.findChild<QPushButton*>("catalogSaveDecision")->click();
    QTRY_VERIFY(donor->isEnabled());
    QCOMPARE(queue->rowCount(), 0);

    donor->setCurrentIndex(donor->findData(original_ref));
    QCOMPARE(reason->text(), "Pending decision note");
    QCOMPARE(attribution->text(), "Edited palette");
    attribution->setText("Only a draft");
    panel.findChild<QPushButton*>("catalogRevertDonor")->click();
    QCOMPARE(attribution->text(), "Edited palette");
    attribution->setText(saved_attribution);
    panel.findChild<QPushButton*>(saved_attribution.isEmpty() ? "catalogClearDonor" : "catalogSaveDonor")->click();
    QTRY_VERIFY(donor->isEnabled());
    QCOMPARE(reason->text(), "Pending decision note");
    QCOMPARE(distinction->text(), "Unpublished difference");
    tabs->setCurrentIndex(2);
    panel.end_session();
    QVERIFY(!totals && !queue && !filter);
    unlock_card();
    QVERIFY(!QTest::currentTestFailed());
    QCOMPARE(panel.findChild<QLineEdit*>("catalogReason")->text(), saved_reason);
    QCOMPARE(panel.findChild<QLineEdit*>("catalogDistinction")->text(), saved_pair);
    panel.end_session();
  }

  void editTraceAndRelock() {
    ApiClient api(qEnvironmentVariable("CA_HOME").toStdString());
    private_catalog::PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.resize(900, 650);
    panel.show();
    panel.consider_auto_unlock();
    QTRY_VERIFY(panel.findChild<QWidget*>("catalogSession"));
    auto* list = panel.findChild<QListWidget*>("catalogReferences");
    QTRY_COMPARE(list->count(), 6);
    auto* notice = panel.findChild<QLabel*>("catalogNotice");
    QTRY_VERIFY(notice->text().contains("5 cards") && notice->text().contains("30 decisions") &&
                notice->text().contains("10 distinctions"));
    auto* preview = panel.findChild<QLabel*>("catalogPreview");
    QTRY_VERIFY(!preview->pixmap().isNull());

    auto* label = panel.findChild<QLineEdit*>("catalogLabel");
    QTRY_VERIFY(label->isEnabled() && !label->text().isEmpty());
    label->setText("Revised synthetic swatch");
    panel.findChild<QPushButton*>("catalogSaveReference")->click();
    QTRY_VERIFY(!list->findItems("Revised synthetic swatch", Qt::MatchExactly).isEmpty());

    auto* pages = panel.findChild<QTabWidget*>("catalogPages");
    pages->setCurrentIndex(1);
    auto* donor = panel.findChild<QComboBox*>("catalogDonorRef");
    QTRY_VERIFY(donor->isEnabled() && donor->count());
    auto* candidates = panel.findChild<QCheckBox*>("catalogCandidatesOnly");
    candidates->setChecked(false);
    const QString ref = "00000000-0000-4000-9000-000000000001";
    donor->setCurrentIndex(donor->findData(ref));
    auto* attribution = panel.findChild<QLineEdit*>("catalogAttribution");
    auto* save_donor = panel.findChild<QPushButton*>("catalogSaveDonor");
    attribution->setText("Amber accents on the clasp");
    save_donor->click();
    QTRY_VERIFY(save_donor->isEnabled());
    QCOMPARE(attribution->text(), "Amber accents on the clasp");
    auto* decision = panel.findChild<QComboBox*>("catalogDecision");
    decision->setCurrentIndex(decision->findData("pass"));
    panel.findChild<QLineEdit*>("catalogReason")->setText("Too close to the amber study");
    auto* save_review = panel.findChild<QPushButton*>("catalogSaveDecision");
    save_review->click();
    QTRY_VERIFY(save_review->isEnabled());
    candidates->setChecked(true);
    QCOMPARE(donor->findData(ref), -1);
    candidates->setChecked(false);
    donor->setCurrentIndex(donor->findData(ref));
    QCOMPARE(decision->currentData().toString(), "pass");
    QCOMPARE(panel.findChild<QLineEdit*>("catalogReason")->text(), "Too close to the amber study");

    panel.findChild<QTabWidget*>("catalogCardPages")->setCurrentIndex(1);
    auto* distinction = panel.findChild<QLineEdit*>("catalogDistinction");
    distinction->setText("Forked crest versus a single point");
    auto* save_pair = panel.findChild<QPushButton*>("catalogSaveDistinction");
    save_pair->click();
    QTRY_VERIFY(save_pair->isEnabled());
    QCOMPARE(distinction->text(), "Forked crest versus a single point");

    pages->setCurrentIndex(2);
    auto* start = panel.findChild<QComboBox*>("catalogTraceStart");
    start->setCurrentIndex(start->findData("pilot.lantern"));
    auto* trace = panel.findChild<QTableWidget*>("catalogTraceRows");
    QTRY_COMPARE(trace->findItems("split", Qt::MatchExactly).size(), 4);
    QVERIFY(!trace->findItems("generation", Qt::MatchExactly).isEmpty());
    start->setCurrentIndex(start->findData("pilot.frost"));
    QTRY_VERIFY(!trace->findItems("gap", Qt::MatchExactly).isEmpty());
    panel.findChild<QComboBox*>("catalogTraceDirection")->setCurrentIndex(1);
    start->setCurrentIndex(start->findData("00000000-0000-4000-9000-000000000001"));
    QTRY_COMPARE(trace->findItems("split", Qt::MatchExactly).size(), 4);
    pages->setCurrentIndex(3);
    auto* seeds = panel.findChild<QTableWidget*>("catalogSeedRows");
    QVERIFY(seeds);
    QTRY_COMPARE(seeds->rowCount(), 3);
    for (const auto* status : {"exact", "ambiguous", "missing"})
      QCOMPARE(seeds->findItems(status, Qt::MatchExactly).size(), 1);

    // An unlock by a second authenticated panel revokes the first panel's
    // lease on the real server while its owner is idle on the seed page.
    QPointer<QWidget> old_preview = preview;
    private_catalog::PrivateCatalogWidget second;
    second.set_api(&api);
    second.show();
    second.consider_auto_unlock();
    QTRY_VERIFY(second.findChild<QWidget*>("catalogSession"));
    QTRY_VERIFY(!panel.findChild<QWidget*>("catalogSession") && !old_preview);
    auto* second_list = second.findChild<QListWidget*>("catalogReferences");
    QTRY_COMPARE(second_list->findItems("Revised synthetic swatch", Qt::MatchExactly).size(), 1);
    second.end_session();
    QVERIFY(!second.findChild<QWidget*>("catalogSession"));
  }

  void discoverEditedReferencesAndRelock() {
    ApiClient api(qEnvironmentVariable("CA_HOME").toStdString());
    private_catalog::PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.resize(900, 650);
    panel.show();
    panel.consider_auto_unlock();
    QTRY_VERIFY(panel.findChild<QWidget*>("catalogSession"));
    auto* list = panel.findChild<QListWidget*>("catalogReferences");
    QTRY_COMPARE(list->count(), 6);
    const auto frost = list->findItems("Frost pattern study", Qt::MatchExactly);
    QCOMPARE(frost.size(), 1);
    const auto frost_id = frost.first()->data(Qt::UserRole).toString();
    list->setCurrentItem(frost.first());
    QPointer<QLineEdit> tags = panel.findChild<QLineEdit*>("catalogReviewedTags");
    QVERIFY(tags);
    QTRY_VERIFY(tags->isEnabled() && tags->text().contains("pattern"));
    tags->setText("reed, foil");
    panel.findChild<QLineEdit*>("catalogLabel")->setText("Winter foil study");
    panel.findChild<QPushButton*>("catalogSaveReference")->click();
    QTRY_COMPARE(list->findItems("Winter foil study", Qt::MatchExactly).size(), 1);
    QTRY_VERIFY(tags->isEnabled() && tags->text().contains("foil"));

    auto* pages = panel.findChild<QTabWidget*>("catalogPages");
    pages->setCurrentIndex(4);
    QPointer<QLineEdit> query = panel.findChild<QLineEdit*>("catalogSearchTags");
    QPointer<QTableWidget> results = panel.findChild<QTableWidget*>("catalogSearchResults");
    auto* status = panel.findChild<QLabel*>("catalogSearchStatus");
    QVERIFY(query && results && status);
    QPointer<QComboBox> picker = panel.findChild<QComboBox*>("catalogTagPicker");
    QVERIFY(picker && picker->findText("foil") > 0);
    query->setText("reed");
    picker->activated(picker->findText("foil"));
    picker->activated(picker->findText("foil"));
    QCOMPARE(query->text(), "reed, foil");
    QTest::keyClick(query, Qt::Key_Return);
    QTRY_COMPARE(results->rowCount(), 2);
    // The full match sorts after Reed by both label and ID, but ranks first.
    QCOMPARE(results->item(0, 0)->text(), "Winter foil study");
    QCOMPARE(results->item(0, 0)->data(Qt::UserRole).toString(), frost_id);
    QCOMPARE(results->item(0, 1)->text(), "100%");
    QCOMPARE(results->item(1, 0)->text(), "Reed binding study");
    QCOMPARE(results->item(1, 1)->text(), "25%");
    QCOMPARE(results->item(1, 2)->text(), "reed");

    panel.findChild<QPushButton*>("catalogTraceResult")->click();
    QCOMPARE(pages->currentIndex(), 2);
    QCOMPARE(panel.findChild<QComboBox*>("catalogTraceStart")->currentData().toString(), frost_id);
    auto* trace = panel.findChild<QTableWidget*>("catalogTraceRows");
    QTRY_VERIFY(!trace->findItems("suggested", Qt::MatchExactly).isEmpty());
    pages->setCurrentIndex(4);
    QTRY_COMPARE(results->rowCount(), 2);

    // Indigo Weaver passed Reed. The remaining study belongs to Winter Court.
    auto* card = panel.findChild<QComboBox*>("catalogSearchCard");
    auto* family = panel.findChild<QComboBox*>("catalogExcludeFamily");
    QVERIFY(card && family);
    QVERIFY(card->findData("pilot.indigo") >= 0);
    card->setCurrentIndex(card->findData("pilot.indigo"));
    QTRY_COMPARE(results->rowCount(), 1);
    QCOMPARE(results->item(0, 0)->text(), "Winter foil study");
    // Review the match on its intended card without changing its decision.
    auto* review = panel.findChild<QPushButton*>("catalogReviewResult");
    QVERIFY(review && review->isVisible() && review->isEnabled());
    review->click();
    QCOMPARE(pages->currentIndex(), 1);
    QCOMPARE(panel.findChild<QComboBox*>("catalogCards")->currentData().toString(), "pilot.indigo");
    auto* donor = panel.findChild<QComboBox*>("catalogDonorRef");
    QTRY_VERIFY(donor->isEnabled() && donor->currentData().toString() == frost_id);
    pages->setCurrentIndex(4);
    QTRY_COMPARE(results->rowCount(), 1);
    QCOMPARE(query->text(), "reed, foil");
    QVERIFY(family->findText("Winter Court") >= 0);
    family->setCurrentIndex(family->findText("Winter Court"));
    QTRY_VERIFY(status->text().contains("No matches"));
    QCOMPARE(results->rowCount(), 0);
    auto* open = panel.findChild<QPushButton*>("catalogOpenResult");
    QVERIFY(open && !open->isEnabled());
    QVERIFY(!panel.findChild<QPushButton*>("catalogTraceResult")->isEnabled());
    QPointer<QLabel> match = panel.findChild<QLabel*>("catalogResultPreview");
    QVERIFY(match && match->pixmap().isNull());

    panel.findChild<QPushButton*>("catalogResetSearch")->click();
    QVERIFY(query->text().isEmpty());
    pages->setCurrentIndex(0);
    auto* note = panel.findChild<QLineEdit*>("catalogNote");
    const auto saved_note = note->text();
    note->setText("Compare the surface finish");
    panel.findChild<QPushButton*>("catalogFindSimilar")->click();
    QCOMPARE(pages->currentIndex(), 4);
    QCOMPARE(panel.findChild<QComboBox*>("catalogSearchSeed")->currentData().toString(), frost_id);
    QTRY_COMPARE(results->rowCount(), 1);
    QCOMPARE(results->item(0, 0)->text(), "Reed binding study");
    const auto reed_id = results->item(0, 0)->data(Qt::UserRole).toString();
    open->click();
    QCOMPARE(pages->currentIndex(), 0);
    QCOMPARE(list->currentItem()->data(Qt::UserRole).toString(), reed_id);
    QTRY_VERIFY(tags->isEnabled() && tags->text().contains("binding"));
    QVERIFY(note->text() != "Compare the surface finish");
    list->setCurrentItem(list->findItems("Winter foil study", Qt::MatchExactly).first());
    QTRY_VERIFY(note->isEnabled() && note->text() == "Compare the surface finish");
    auto* discard = panel.findChild<QPushButton*>("catalogDiscardDraft");
    QVERIFY(discard->isEnabled());
    discard->click();
    QCOMPARE(note->text(), saved_note);
    QVERIFY(!discard->isEnabled());
    note->setText("Discard at relock");
    pages->setCurrentIndex(4);
    QTRY_COMPARE(results->rowCount(), 1);
    QPointer<QLabel> seed = panel.findChild<QLabel*>("catalogSeedPreview");
    QVERIFY(seed);
    QTRY_VERIFY(!seed->pixmap().isNull() && !match->pixmap().isNull());
    QVERIFY(seed->pixmap().toImage() != match->pixmap().toImage());
    QPointer<QCheckBox> hybrid = panel.findChild<QCheckBox*>("catalogHybrid");
    QPointer<QLabel> details = panel.findChild<QLabel*>("catalogMatchDetails");
    QVERIFY(hybrid && details);
    if (qEnvironmentVariableIsSet("CA_TEST_REQUIRE_HYBRID")) QVERIFY(hybrid->isVisible());
    if (hybrid->isVisible()) {
      QVERIFY(!hybrid->isChecked() && hybrid->isEnabled());
      hybrid->click();
      QTRY_COMPARE(results->rowCount(), 5);
      QVERIFY(details->text().contains("DINOv2") && details->text().contains("SigLIP"));
      // Blocking Indigo Loom also suppresses its exact duplicate in River Workshop.
      family->setCurrentIndex(family->findText("Indigo Loom"));
      QTRY_COMPARE(results->rowCount(), 3);
      QTRY_VERIFY(!seed->pixmap().isNull() && !match->pixmap().isNull());
    }
    panel.end_session();
    QVERIFY(!tags && !query && !results && !seed && !match && !picker && !hybrid && !details);
    panel.consider_auto_unlock();
    QTRY_VERIFY(panel.findChild<QWidget*>("catalogSession"));
    list = panel.findChild<QListWidget*>("catalogReferences");
    QTRY_COMPARE(list->findItems("Winter foil study", Qt::MatchExactly).size(), 1);
    list->setCurrentItem(list->findItems("Winter foil study", Qt::MatchExactly).first());
    note = panel.findChild<QLineEdit*>("catalogNote");
    QTRY_VERIFY(note->isEnabled() && note->text() == saved_note);
    panel.end_session();
  }

  void addEpisodeFilesToExistingSeries() {
    ApiClient api(qEnvironmentVariable("CA_HOME").toStdString());
    private_catalog::PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.resize(1580, 1050);
    panel.show();
    QTRY_VERIFY(panel.findChild<QWidget*>("sourceGrid"));
    auto* sources = panel.findChild<QWidget*>("sourceGrid");
    auto* editor = panel.findChild<QWidget*>("sourceEditor");
    auto* name = editor->findChild<QLineEdit*>("libraryName");
    sources->findChild<QPushButton*>("libraryAdd")->click();
    name->setText("Paper Moon");
    editor->findChild<QPushButton*>("librarySave")->click();
    QTRY_VERIFY(editor->isEnabled() && name->text() == "Paper Moon");
    auto* add = editor->findChild<QPushButton*>("libraryAddEpisodes");
    QTRY_VERIFY(add->isVisible());
    auto* episodes = editor->findChild<QListWidget*>("libraryEpisodes");
    QCOMPARE(episodes->count(), 0);

    QTemporaryDir directory;
    QVERIFY(directory.isValid());
    QStringList paths;
    for (const auto* file : {"Paper Moon - 03.mp4", "Paper Moon - 04 [test].mkv", "Paper Moon - 03v2.mp4",
                             "readme.txt"}) {
      QFile out(directory.filePath(file));
      QVERIFY(out.open(QIODevice::WriteOnly));
      paths << directory.filePath(file);
    }
    auto* picker = static_cast<private_catalog::LibraryEditor*>(editor);
    picker->addEpisodeFiles(paths);
    auto* dialog = panel.findChild<QDialog*>("libraryAddEpisodesDialog");
    QVERIFY(dialog);
    auto* rows = dialog->findChild<QTableWidget*>("addEpisodeFiles");
    QCOMPARE(rows->rowCount(), 3);  // the .txt file is ignored
    auto* submit = dialog->findChild<QPushButton*>("addEpisodeSubmit");
    auto statusOf = [rows](const QString& file) {
      for (int i = 0; i < rows->rowCount(); ++i)
        if (rows->item(i, 0)->text() == file) return rows->item(i, 2)->text();
      return QString{};
    };
    QCOMPARE(statusOf("Paper Moon - 03.mp4"), "New");
    QCOMPARE(statusOf("Paper Moon - 04 [test].mkv"), "New");
    QCOMPARE(statusOf("Paper Moon - 03v2.mp4"), "Duplicate number in selection");
    QVERIFY(submit->isEnabled());
    // Fix the clash by renumbering the duplicate, then add all three in one request.
    for (int i = 0; i < rows->rowCount(); ++i) {
      if (rows->item(i, 0)->text() != "Paper Moon - 03v2.mp4") continue;
      qobject_cast<QSpinBox*>(rows->cellWidget(i, 1))->setValue(5);
      rows->item(i, 0)->setCheckState(Qt::Checked);
    }
    QCOMPARE(statusOf("Paper Moon - 03v2.mp4"), "New");
    submit->click();
    QTRY_COMPARE(episodes->count(), 3);
    QVERIFY(episodes->item(0)->text().startsWith("#3 "));
    QVERIFY(episodes->item(1)->text().startsWith("#4 "));
    QVERIFY(episodes->item(2)->text().startsWith("#5 "));
    QCOMPARE(editor->findChild<QLineEdit*>("libraryLocalFile")->text(), directory.filePath("Paper Moon - 03.mp4"));
    QTRY_VERIFY(editor->isEnabled());

    // The same files again are recognised as registered, so nothing can be submitted twice.
    picker->addEpisodeFiles({directory.filePath("Paper Moon - 03.mp4"), directory.filePath("Paper Moon - 04 [test].mkv")});
    dialog = panel.findChild<QDialog*>("libraryAddEpisodesDialog");
    QVERIFY(dialog);
    rows = dialog->findChild<QTableWidget*>("addEpisodeFiles");
    QCOMPARE(rows->item(0, 2)->text(), "Already added");
    QVERIFY(!dialog->findChild<QPushButton*>("addEpisodeSubmit")->isEnabled());
    dialog->findChild<QPushButton*>("addEpisodeCancel")->click();
    QTRY_VERIFY(!panel.findChild<QDialog*>("libraryAddEpisodesDialog"));
    QCOMPARE(episodes->count(), 3);
  }
};

class PersonalCatalogTest : public QObject {
  Q_OBJECT

 private slots:
  void desktopReferencePersistsAcrossRelock() {
    ApiClient api(qEnvironmentVariable("CA_HOME").toStdString());
    private_catalog::PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.show();

    panel.consider_auto_unlock();
    QTRY_VERIFY(panel.findChild<QWidget*>("catalogSession"));
    QVERIFY(panel.findChild<QLabel*>("catalogStatus")->text().contains("Personal catalog"));
    auto* add = panel.findChild<QPushButton*>("catalogAddReference");
    QVERIFY(add);
    add->click();
    auto* prompt = panel.findChild<QInputDialog*>();
    QVERIFY(prompt);
    const auto label = QStringLiteral("Disposable desktop reference");
    prompt->setTextValue(label);
    prompt->accept();
    QPointer list = panel.findChild<QListWidget*>("catalogReferences");
    QTRY_COMPARE(list->findItems(label, Qt::MatchExactly).size(), 1);
    panel.end_session();
    QVERIFY(!list);

    panel.consider_auto_unlock();
    QTRY_VERIFY(panel.findChild<QWidget*>("catalogSession"));
    list = panel.findChild<QListWidget*>("catalogReferences");
    QTRY_COMPARE(list->findItems(label, Qt::MatchExactly).size(), 1);
    panel.end_session();
  }
};

// run_catalog_pilot.py supplies a disposable CA_HOME, service and launch capability.
int main(int argc, char** argv) {
  if (qEnvironmentVariableIsEmpty("CA_HOME") || qEnvironmentVariableIsEmpty("CA_CONTROL_URL"))
    return 77;
  QApplication app(argc, argv);
  const auto mode = qgetenv("RP_CATALOG_SESSION_MODE");
  if (mode == "personal" && qgetenv("CA_TEST_DISPOSABLE_CATALOG") == "1") {
    PersonalCatalogTest test;
    return QTest::qExec(&test, 1, argv);
  }
  if (mode != "synthetic") return 77;
  CatalogPilotTest test;
  return QTest::qExec(&test, 1, argv);
}

#include "private_catalog_live_test.moc"
