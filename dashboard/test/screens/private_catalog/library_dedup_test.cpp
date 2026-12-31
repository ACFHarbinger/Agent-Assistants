#include "core/server_config.hpp"
#include "screens/private_catalog/library_dedup.hpp"
#include "support/isolated_settings.hpp"

#include <QApplication>
#include <QDialog>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPushButton>
#include <QScopeGuard>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>

#include <filesystem>

using namespace rp::dashboard;

class LibraryDedupTest final : public QObject {
  Q_OBJECT

 private slots:
  void reviewAcrossFolders() {
    namespace fs = std::filesystem;
    const auto app = resolve_repo_root(QCoreApplication::applicationDirPath().toStdString(),
                                       fs::current_path());
    const auto host = resolve_host_root(app);
    if (!fs::is_regular_file(host / "pipeline/src/web/crawl_dedup.py"))
      QSKIP("Requires a Rogue Play host checkout with the dedup CLI");

    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto root = QFileInfo(temp.path()).canonicalFilePath();
    QVERIFY(!root.isEmpty());
    const QString folder = root + "/new crawl";
    const QString against = root + "/existing library";
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(QDir().mkpath(against));
    const auto keep = against + "/original.png";
    const auto selected = folder + "/copy.png";
    const auto untouched = folder + "/other.png";
    const auto locked = folder + "/original-locked.png";
    const auto near = folder + "/near.png";
    const auto moved = folder + "/_dupes/copy.png";
    QImage image(84, 64, QImage::Format_RGB32);
    image.fill(Qt::darkCyan);
    image.setPixelColor(10, 10, Qt::white);
    QVERIFY(image.save(keep));
    QVERIFY(QFile::copy(keep, selected));
    QVERIFY(QFile::copy(keep, untouched));
    QVERIFY(QFile::copy(keep, locked));
    QVERIFY(image.scaled(42, 32, Qt::KeepAspectRatio, Qt::SmoothTransformation).save(near));

    QWidget parent;
    bool reviewed = false;
    QTimer::singleShot(0, &parent, [&] {
      auto* dialog = parent.findChild<QDialog*>("libraryDedupDialog");
      const auto cleanup = qScopeGuard([&] {
        for (auto* child : parent.findChildren<QDialog*>()) child->done(QDialog::Rejected);
      });
      QVERIFY(dialog);
      auto* target = dialog->findChild<QLineEdit*>("dedupFolder");
      auto* library = dialog->findChild<QLineEdit*>("dedupAgainst");
      auto* scan = dialog->findChild<QPushButton*>("dedupScan");
      auto* move = dialog->findChild<QPushButton*>("dedupMove");
      auto* status = dialog->findChild<QLabel*>("dedupStatus");
      auto* pairs = dialog->findChild<QListWidget*>("dedupPairs");
      auto* hints = dialog->findChild<QListWidget*>("dedupHints");
      QVERIFY(target && library && scan && move && status && pairs && hints);
      target->setText(folder);
      library->setText(against);
      scan->click();
      QTRY_VERIFY_WITH_TIMEOUT(scan->isEnabled(), 15000);
      QVERIFY2(pairs->count() == 3, qPrintable(status->text()));
      QVERIFY(pairs->findItems("original-locked.png", Qt::MatchContains).isEmpty());
      QVERIFY(pairs->findItems("near.png", Qt::MatchContains).isEmpty());
      // Each of the four originals forms a hint with the resized image.
      QCOMPARE(hints->count(), 4);
      for (int i = 0; i < hints->count(); ++i) {
        QVERIFY(hints->item(i)->text().contains("near.png"));
        QVERIFY(!(hints->item(i)->flags() & Qt::ItemIsUserCheckable));
      }
      QVERIFY(!move->isEnabled());
      for (int i = 0; i < pairs->count(); ++i)
        QCOMPARE(pairs->item(i)->checkState(), Qt::Unchecked);
      // The locked original takes precedence over the copy in the comparison folder.
      const auto copies = pairs->findItems("\ncopy.png", Qt::MatchEndsWith);
      QCOMPARE(copies.size(), 1);
      pairs->setCurrentItem(copies.front());
      int previews = 0;
      QString details;
      for (auto* label : dialog->findChildren<QLabel*>()) {
        if (!label->pixmap().isNull()) ++previews;
        details += label->text();
      }
      QCOMPARE(previews, 2);
      QVERIFY(details.contains(locked));
      QVERIFY(details.contains(selected));
      QVERIFY(QFile::exists(selected));
      QVERIFY(!QDir(folder + "/_dupes").exists());

      copies.front()->setCheckState(Qt::Checked);
      QVERIFY(move->isEnabled());
      for (auto answer : {QMessageBox::No, QMessageBox::Yes}) {
        bool confirmed = false;
        QTimer::singleShot(0, dialog, [&, answer] {
          auto* box = dialog->findChild<QMessageBox*>();
          if (!box) return;
          confirmed = box->defaultButton() == box->button(QMessageBox::No) &&
                      box->detailedText().contains(selected) &&
                      !box->detailedText().contains(untouched);
          box->button(answer)->click();
        });
        move->click();
        QVERIFY(confirmed);
        QTRY_VERIFY_WITH_TIMEOUT(scan->isEnabled(), 15000);
        QVERIFY(QFile::exists(keep));
        QVERIFY(QFile::exists(untouched));
        QVERIFY(QFile::exists(locked));
        QVERIFY(QFile::exists(near));
        if (answer == QMessageBox::No) {
          QVERIFY(QFile::exists(selected));
          QVERIFY(!QFile::exists(moved));
        }
      }
      QVERIFY2(QFile::exists(moved), qPrintable(status->text()));
      QVERIFY(!QFile::exists(selected));
      QCOMPARE(QImage(moved), QImage(keep));
      QCOMPARE(pairs->count(), 0);
      QVERIFY(!move->isEnabled());
      reviewed = true;
    });
    private_catalog::openLibraryDedup(&parent);
    QVERIFY(reviewed);
  }
};

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  LibraryDedupTest test;
  return QTest::qExec(&test, argc, argv);
}
#include "library_dedup_test.moc"
