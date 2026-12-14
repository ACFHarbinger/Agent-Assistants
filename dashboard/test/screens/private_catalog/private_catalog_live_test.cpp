#include "screens/private_catalog/private_catalog_screen.hpp"

#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QInputDialog>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QTableWidget>
#include <QTabWidget>
#include <QtTest>

using namespace rp::dashboard;

class CatalogPilotTest : public QObject {
  Q_OBJECT

 private slots:
  void reviewQueuePreservesDraftsUntilRelock() {
    ApiClient api(qEnvironmentVariable("CA_HOME").toStdString());
    private_catalog::PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.resize(900, 620);
    panel.show();
    auto unlock_card = [&panel] {
      panel.findChild<QPushButton*>("catalogUnlock")->click();
      QTRY_VERIFY(panel.findChild<QWidget*>("catalogSession"));
      panel.findChild<QTabWidget*>("catalogPages")->setCurrentIndex(1);
      auto* cards = panel.findChild<QComboBox*>("catalogCards");
      QTRY_VERIFY(cards->findData("pilot.reed") >= 0);
      cards->setCurrentIndex(cards->findData("pilot.reed"));
      QTRY_VERIFY(panel.findChild<QComboBox*>("catalogDonorRef")->isEnabled());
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
    panel.findChild<QPushButton*>("catalogRelock")->click();
    QVERIFY(!totals && !queue && !filter);
    unlock_card();
    QVERIFY(!QTest::currentTestFailed());
    QCOMPARE(panel.findChild<QLineEdit*>("catalogReason")->text(), saved_reason);
    QCOMPARE(panel.findChild<QLineEdit*>("catalogDistinction")->text(), saved_pair);
    panel.findChild<QPushButton*>("catalogRelock")->click();
  }

  void editTraceAndRelock() {
    ApiClient api(qEnvironmentVariable("CA_HOME").toStdString());
    private_catalog::PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.resize(900, 650);
    panel.show();
    auto* unlock = panel.findChild<QPushButton*>("catalogUnlock");
    unlock->click();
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
    second.findChild<QPushButton*>("catalogUnlock")->click();
    QTRY_VERIFY(second.findChild<QWidget*>("catalogSession"));
    QTRY_VERIFY(!panel.findChild<QWidget*>("catalogSession") && !old_preview);
    auto* second_list = second.findChild<QListWidget*>("catalogReferences");
    QTRY_COMPARE(second_list->findItems("Revised synthetic swatch", Qt::MatchExactly).size(), 1);
    second.findChild<QPushButton*>("catalogRelock")->click();
    QVERIFY(!second.findChild<QWidget*>("catalogSession"));
  }

  void discoverEditedReferencesAndRelock() {
    ApiClient api(qEnvironmentVariable("CA_HOME").toStdString());
    private_catalog::PrivateCatalogWidget panel;
    panel.set_api(&api);
    panel.resize(900, 650);
    panel.show();
    panel.findChild<QPushButton*>("catalogUnlock")->click();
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
    panel.findChild<QPushButton*>("catalogRelock")->click();
    QVERIFY(!tags && !query && !results && !seed && !match && !picker && !hybrid && !details);
    panel.findChild<QPushButton*>("catalogUnlock")->click();
    QTRY_VERIFY(panel.findChild<QWidget*>("catalogSession"));
    list = panel.findChild<QListWidget*>("catalogReferences");
    QTRY_COMPARE(list->findItems("Winter foil study", Qt::MatchExactly).size(), 1);
    list->setCurrentItem(list->findItems("Winter foil study", Qt::MatchExactly).first());
    note = panel.findChild<QLineEdit*>("catalogNote");
    QTRY_VERIFY(note->isEnabled() && note->text() == saved_note);
    panel.findChild<QPushButton*>("catalogRelock")->click();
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

    auto* unlock = panel.findChild<QPushButton*>("catalogUnlock");
    auto* lock = panel.findChild<QPushButton*>("catalogRelock");
    unlock->click();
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
    lock->click();
    QVERIFY(!list);

    unlock->click();
    QTRY_VERIFY(panel.findChild<QWidget*>("catalogSession"));
    list = panel.findChild<QListWidget*>("catalogReferences");
    QTRY_COMPARE(list->findItems(label, Qt::MatchExactly).size(), 1);
    lock->click();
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
