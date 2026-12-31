#include "screens/deduplicator/screen.hpp"

#include <algorithm>
#include <QApplication>
#include <QComboBox>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMessageBox>
#include <QPainter>
#include <QProgressBar>
#include <QPushButton>
#include <QTemporaryDir>
#include <QTimer>
#include <QtTest>
#include <QKeyEvent>

#include "core/nav_registry.hpp"
#include "core/server_config.hpp"
#include "core/theme.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard;

namespace {
QImage sample(QColor sky, QColor ridge) {
  QImage image(480, 320, QImage::Format_RGB32);
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing);
  QLinearGradient colors(0, 0, 0, image.height());
  colors.setColorAt(0, sky);
  colors.setColorAt(1, QColor("#f6ac8a"));
  p.fillRect(image.rect(), colors);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor("#ffe3a2"));
  p.drawEllipse(QPoint(302, 130), 60, 60);
  p.setBrush(ridge.lighter(155));
  p.drawPolygon(QPolygon{{0, 230}, {80, 147}, {142, 175}, {224, 92}, {334, 242},
                          {436, 156}, {480, 186}, {480, 320}, {0, 320}});
  p.setBrush(ridge);
  p.drawPolygon(QPolygon{{0, 135}, {104, 214}, {205, 188}, {267, 234}, {399, 158},
                          {480, 234}, {480, 320}, {0, 320}});
  return image;
}
}  // namespace

class DeduplicatorTest final : public QObject {
  Q_OBJECT

 private slots:
  void largeReview() {
    namespace fs = std::filesystem;
    const auto host = resolve_host_root(resolve_repo_root(
        QCoreApplication::applicationDirPath().toStdString(), fs::current_path()));
    if (!fs::is_regular_file(host / "pipeline/src/web/crawl_dedup.py"))
      QSKIP("Requires the Rogue Play host CLI");
    QTemporaryDir temp;
    QVERIFY(temp.isValid());
    const auto folder = temp.path() + "/frames Ω";
    QVERIFY(QDir().mkpath(folder));
    const auto keep = folder + "/000.png";
    QVERIFY(sample(Qt::blue, Qt::darkBlue).save(keep));
    constexpr int copies = 400;
    for (int i = 1; i <= copies; ++i)
      QVERIFY(QFile::copy(keep, folder + QString("/frame %1.png").arg(i)));

    deduplicator::DeduplicatorWidget view;
    view.show();
    auto* source = view.findChild<QLineEdit*>("dedupFolder");
    auto* scan = view.findChild<QPushButton*>("dedupScan");
    auto* status = view.findChild<QLabel*>("dedupStatus");
    auto* bar = view.findChild<QProgressBar*>("dedupProgress");
    QVERIFY(bar && source && scan && status);
    source->setText(temp.path());
    int ticks = 0;
    QTimer heartbeat;
    connect(&heartbeat, &QTimer::timeout, &view, [&] { ++ticks; });
    heartbeat.start(10);
    bool hashing = false, rechecking = false, stop = true;
    connect(bar, &QProgressBar::valueChanged, &view, [&](int value) {
      if (value > 0 && value < bar->maximum()) {
        hashing |= bar->format().startsWith("Hashing") && bar->maximum() == copies + 1;
        rechecking |= bar->format().startsWith("Rechecking");
      }
      if (stop && bar->format().startsWith("Quarantining") && bar->maximum() == copies) {
        stop = false;
        scan->click();
      }
    });
    for (int pass = 0; pass < 2; ++pass) {
      ticks = 0;
      scan->click();
      QTRY_VERIFY_WITH_TIMEOUT(!view.busy(), 20000);
      QVERIFY2(hashing && ticks > 2, qPrintable(status->text()));
      view.findChild<QPushButton*>("dedupSelectAll")->click();
      QTimer::singleShot(0, &view, [&] {
        if (auto* box = view.findChild<QMessageBox*>()) box->button(QMessageBox::Yes)->click();
      });
      view.findChild<QPushButton*>("dedupMove")->click();
      QVERIFY(view.moving());
      ticks = 0;
      QTRY_VERIFY_WITH_TIMEOUT(!view.busy(), 20000);
      QVERIFY2(rechecking && !stop && ticks > 2, qPrintable(status->text()));
      const auto moved = QDir(folder + "/_dupes").entryList(QDir::Files).size();
      QCOMPARE(QDir(folder).entryList(QDir::Files).size() + moved, copies + 1);
      QVERIFY(QFile::exists(keep));
      if (!pass) {
        QVERIFY2(status->text().contains("Cancelled"), qPrintable(status->text()));
        QVERIFY(status->text().contains(QString("%1 moved, %2 remaining").arg(moved).arg(copies - moved)));
      } else {
        QCOMPARE(moved, copies);
        QVERIFY(status->text().contains("0 remaining"));
      }
    }
  }

  void scanAndQuarantine() {
    namespace fs = std::filesystem;
    const auto host = resolve_host_root(resolve_repo_root(
        QCoreApplication::applicationDirPath().toStdString(), fs::current_path()));
    if (!fs::is_regular_file(host / "pipeline/src/web/crawl_dedup.py"))
      QSKIP("Requires the Rogue Play host CLI");

    QTemporaryDir temp(QDir::tempPath() + "/dedup-XXXXXX");
    const auto base = QFileInfo(temp.path()).canonicalFilePath();
    QVERIFY(temp.isValid() && !base.isEmpty());
    const QString folder = base + "/incoming frames";
    const QString archive = base + "/library";
    QVERIFY(QDir().mkpath(folder));
    QVERIFY(QDir().mkpath(archive));
    auto image = sample(QColor("#304c85"), QColor("#2c2d52"));
    const auto keep = archive + "/sunset.png";
    const auto copy = folder + "/01 sunset.png";
    const auto untouched = folder + "/02 sunset.png";
    const auto locked = folder + "/sunset-locked.png";
    const auto moved = folder + "/_dupes/01 sunset.png";
    QVERIFY(image.save(keep));
    for (const auto& dest : {copy, untouched, locked}) QVERIFY(QFile::copy(keep, dest));
    image = sample(QColor("#902214"), QColor("#74100f"));
    QVERIFY(image.save(archive + "/ridge.png"));
    QVERIFY(image.scaled(240, 160, Qt::KeepAspectRatio, Qt::SmoothTransformation)
                .save(folder + "/ridge-small.png"));
    image = sample(QColor("#1d4d3a"), QColor("#16382b"));
    QVERIFY(image.save(archive + "/moon.png"));
    QVERIFY(QFile::copy(archive + "/moon.png", folder + "/moon-copy.png"));

    QProcess cli;
    cli.setWorkingDirectory(QString::fromStdString(host.string()));
    QString python = qEnvironmentVariable("ROGUE_PLAY_PIPELINE_PYTHON");
    if (python.isEmpty()) {
      const auto local = host / ".venv/bin/python";
      python = fs::is_regular_file(local) ? QString::fromStdString(local.string()) : "python3";
    }
    cli.start(python, {"-m", "pipeline.src.web.crawl_dedup", folder, "--against", archive});
    QVERIFY(cli.waitForFinished(15000));
    QCOMPARE(cli.exitCode(), 0);
    const auto report = QJsonDocument::fromJson(cli.readAllStandardOutput()).object();

    QWidget hostWidget;
    deduplicator::DeduplicatorScreen screen(&hostWidget);
    const auto hints = screen.shortcuts();
    const auto has_hint = [&](const char* key) {
      return std::any_of(hints.begin(), hints.end(),
                         [&](const ShortcutHint& hint) { return hint.keys == key; });
    };
    QVERIFY(has_hint("K") && has_hint("H") && has_hint("U") && has_hint("B"));
    QVERIFY(has_hint("Z / Ctrl+Z") && has_hint("[ / ]"));
    const auto description = screen.descriptor();
    const auto entries = default_screen_descriptors();
    QVERIFY(std::any_of(entries.begin(), entries.end(), [&](const auto& item) {
      return item.id == description.id && item.label == "Deduplicator" && item.group == "Dataset & Models";
    }));
    QWidget* view = screen.widget();
    view->setWindowFlag(Qt::Window);
    view->setProperty("theme_id", "velvet");
    view->setStyleSheet(QString::fromStdString(stylesheet_for_theme("velvet")));
    view->resize(1230, 790);
    view->show();
    auto* source = view->findChild<QLineEdit*>("dedupFolder");
    auto* library = view->findChild<QLineEdit*>("dedupAgainst");
    auto* scan = view->findChild<QPushButton*>("dedupScan");
    auto* move = view->findChild<QPushButton*>("dedupMove");
    auto* all = view->findChild<QPushButton*>("dedupSelectAll");
    auto* clear = view->findChild<QPushButton*>("dedupClear");
    auto* pairs = view->findChild<QListWidget*>("dedupPairs");
    auto* hint_list = view->findChild<QListWidget*>("dedupHints");
    auto* hints_note = view->findChild<QLabel*>("dedupHintsNote");
    auto* status = view->findChild<QLabel*>("dedupStatus");
    auto* groups = view->findChild<QComboBox*>("dedupGroups");
    auto* mode = view->findChild<QComboBox*>("dedupMode");
    QVERIFY(source && library && scan && move && all && clear && pairs && hint_list && hints_note &&
            status && mode);
    source->setText(folder);
    library->setText(archive);
    scan->click();
    QCOMPARE(scan->text(), "Cancel scan");
    scan->click();
    QTRY_VERIFY_WITH_TIMEOUT(source->isEnabled(), 15000);
    QVERIFY(status->text().contains("cancelled"));
    QCOMPARE(pairs->count(), 0);
    scan->click();
    QTRY_VERIFY_WITH_TIMEOUT(source->isEnabled(), 15000);
    QVERIFY2(pairs->count() == 4, qPrintable(status->text()));
    QCOMPARE(status->text(), report.value("summary").toString());
    QVERIFY(pairs->findItems("sunset-locked.png", Qt::MatchContains).isEmpty());
    QVERIFY(pairs->findItems("ridge-small.png", Qt::MatchContains).isEmpty());
    QVERIFY(pairs->findItems("\nsunset.png", Qt::MatchEndsWith).size() == 1);
    QVERIFY(pairs->findItems("01 sunset.png", Qt::MatchContains).size() == 1);
    QVERIFY(pairs->findItems("02 sunset.png", Qt::MatchContains).size() == 1);
    QVERIFY(pairs->findItems("moon-copy.png", Qt::MatchContains).size() == 1);
    QVERIFY2(hint_list->count() >= 1, qPrintable(status->text()));
    QVERIFY(hint_list->findItems("ridge-small.png", Qt::MatchContains).size() == 1);
    QVERIFY(!(hint_list->item(0)->flags() & Qt::ItemIsUserCheckable));
    QVERIFY(hints_note->text().contains("never merged"));
    if (report.contains("hints")) {
      QVERIFY(hint_list->item(0)->text().contains("dHash") ||
              hint_list->item(0)->text().contains("pHash"));
    } else {
      QVERIFY(hint_list->item(0)->text().contains("distances not in this report") ||
              hints_note->text().contains("did not send distances"));
    }
    QVERIFY(!move->isEnabled());
    QVERIFY(groups && groups->count() == 3 && groups->currentIndex() == 0);
    groups->setCurrentIndex(1);
    QVERIFY(pairs->item(pairs->count() - 1)->isHidden());
    groups->setCurrentIndex(0);
    QVERIFY(!pairs->item(pairs->count() - 1)->isHidden());
    QVERIFY(!QDir(folder + "/_dupes").exists());
    pairs->setFocus();
    pairs->setCurrentRow(0);
    QTest::keyClick(view, Qt::Key_K);
    QVERIFY(pairs->item(0)->text().contains("Keep"));
    QTest::keyClick(view, Qt::Key_H);
    QVERIFY(pairs->count() == 3);
    QTest::keyClick(view, Qt::Key_Z);
    QCOMPARE(pairs->count(), 4);
    QVERIFY(pairs->currentItem());
    QTest::keyClick(view, Qt::Key_U);
    QVERIFY(pairs->currentItem()->text().contains("Uncertain"));
    QTest::keyClick(view, Qt::Key_B);
    QVERIFY(pairs->currentItem()->text().contains("Bridge"));
    pairs->setCurrentRow(0);
    const QString first_id = pairs->currentItem()->data(Qt::UserRole).toString();
    QTest::keyClick(view, Qt::Key_BracketRight);
    QVERIFY(pairs->currentItem());
    QVERIFY(pairs->currentItem()->data(Qt::UserRole).toString() != first_id);
    QTest::keyClick(view, Qt::Key_BracketLeft);
    QCOMPARE(pairs->currentItem()->data(Qt::UserRole).toString(), first_id);
    const auto selected = pairs->findItems("01 sunset.png", Qt::MatchContains);
    QCOMPARE(selected.size(), 1);
    pairs->setCurrentItem(selected.front());
    all->click();
    QVERIFY(move->text().contains("(4)"));
    hint_list->setCurrentRow(0);
    QVERIFY(!move->text().contains("(5)"));
    QVERIFY(QFile::exists(folder + "/ridge-small.png"));
    clear->click();
    QVERIFY(!move->isEnabled());
    selected.front()->setCheckState(Qt::Checked);
    const auto pictures = qEnvironmentVariable("DEDUP_TEST_PICTURES");
    for (int i = 0; i < mode->count(); ++i) {
      mode->setCurrentIndex(i);
      QCoreApplication::processEvents();
      if (!pictures.isEmpty() && (i == 0 || i == 1)) {
        const auto suffix = i == 0 ? "/deduplicator-pair.png" : "/deduplicator-swipe.png";
        QVERIFY(view->grab().save(pictures + suffix));
      }
    }

    bool checked = false;
    auto answer = [&](QMessageBox::StandardButton choice) {
      checked = false;
      QTimer::singleShot(0, view, [&, choice] {
        auto* confirm = view->findChild<QMessageBox*>();
        if (!confirm) return;
        checked = confirm->defaultButton() == confirm->button(QMessageBox::No) &&
                  confirm->detailedText().contains(copy) && !confirm->detailedText().contains(untouched);
        if (!pictures.isEmpty() && choice == QMessageBox::No)
          checked &= confirm->grab().save(pictures + "/deduplicator-confirm.png");
        confirm->button(choice)->click();
      });
      move->click();
    };
    answer(QMessageBox::No);
    QVERIFY(checked && QFile::exists(copy) && !QFile::exists(moved));
    QVERIFY(QFile::copy(keep, folder + "/new copy.png"));
    answer(QMessageBox::Yes);
    QVERIFY(checked);
    QTRY_VERIFY_WITH_TIMEOUT(source->isEnabled(), 15000);
    QVERIFY2(status->text().contains("changed since review"), qPrintable(status->text()));
    QVERIFY(QFile::exists(copy) && !QFile::exists(moved));
    QVERIFY(!move->isEnabled());
    scan->click();
    QTRY_VERIFY_WITH_TIMEOUT(source->isEnabled(), 15000);
    const auto rescanned = pairs->findItems("01 sunset.png", Qt::MatchContains);
    QCOMPARE(rescanned.size(), 1);
    rescanned.front()->setCheckState(Qt::Checked);
    answer(QMessageBox::Yes);
    QVERIFY(checked && !screen.can_close());
    QTRY_VERIFY_WITH_TIMEOUT(source->isEnabled(), 15000);
    QVERIFY2(QFile::exists(moved) && !QFile::exists(copy), qPrintable(status->text()));
    QVERIFY(QFile::exists(keep) && QFile::exists(untouched) && QFile::exists(locked));
    QVERIFY(QFile::exists(folder + "/ridge-small.png"));
    QVERIFY(QFile::exists(folder + "/moon-copy.png"));
    QCOMPARE(QDir(folder + "/_dupes").entryList(QDir::Files), QStringList{"01 sunset.png"});
    QCOMPARE(pairs->count(), 0);
    QVERIFY(!move->isEnabled() && screen.can_close());
  }
};

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated;
  QApplication app(argc, argv);
  DeduplicatorTest test;
  return QTest::qExec(&test, argc, argv);
}

#include "gui_smoke_test.moc"
