#include "../ca_tasks/fake_control.hpp"
#include "screens/private_catalog/private_catalog_screen.hpp"

#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPointer>
#include <QPushButton>
#include <QSignalSpy>
#include <QTabWidget>
#include <QtTest>

using namespace rp::dashboard;
using private_catalog::PrivateCatalogWidget;

namespace {
const QByteArray base = "/private/provenance/";
const QByteArray grant = R"({"mode":"synthetic","lease":"fixture-lease","expires_in":300})";
const QByteArray rows = R"({"counts":{"cards":1,"decisions":0,"distinctions":0},
  "cards":[{"asset_id":"card-1","form_id":"form-1","label":"Fixture card"}],
  "refs":[{"ref_id":"ref-1","label":"Private fixture"}],"ref_id":"ref-1","label":"Private fixture",
  "note":"Private note","donors":{},"reviews":{},"distinctions":{},"rows":[]})";

struct Fixture {
  test::FakeControl origin;
  ApiClient api{{validate_control_url("http://127.0.0.1:" + std::to_string(origin.port())).url,
                 {true, "Bearer fixture-operator", "fixture", {}}}};
  PrivateCatalogWidget panel;

  Fixture() {
    reply("unlock", grant);
    reply("query", rows);
    reply("lock", "{}");
    reply("watch", "{}");
    delay("watch", 30000);
    delay("preview", 500);
    origin.reply("POST " + base + "preview", 200, "late preview");
    panel.set_api(&api);
    panel.show();
  }

  void reply(const QByteArray& route, const QByteArray& body) {
    origin.reply("POST " + base + route, 200, body);
  }
  void delay(const QByteArray& route, int ms) { origin.delay("POST " + base + route, ms); }
  int calls(const QByteArray& route) const { return origin.count("POST", base + route); }
  void unlock() { panel.findChild<QPushButton*>("catalogUnlock")->click(); }
  QWidget* session() { return panel.findChild<QWidget*>("catalogSession"); }
};
}  // namespace

class PrivateCatalogTest : public QObject {
  Q_OBJECT

 private slots:
  void relockClearsEditsAndLateReplies() {
    Fixture f;
    f.unlock();
    QTRY_VERIFY(f.session());
    QTRY_VERIFY(f.panel.findChild<QListWidget*>("catalogReferences")->count() == 1);
    QTRY_VERIFY(f.calls("preview") == 1);
    QPointer<QWidget> session = f.session();
    QPointer<QLineEdit> field = f.panel.findChild<QLineEdit*>("catalogNote");
    QVERIFY(field);
    field->setText("unsaved synthetic canary");
    f.panel.findChild<QPushButton*>("catalogRelock")->click();
    QVERIFY(!session && !field && !f.session());
    QTRY_COMPARE(f.calls("lock"), 1);
    QTest::qWait(550);  // the old preview reply is now deliverable
    QVERIFY(!f.session());
    QVERIFY(!f.panel.findChild<QLabel*>("catalogPreview"));
    QVERIFY(f.panel.findChild<QLabel*>("catalogStatus")->text().contains("Locked"));
  }

  void unlockCancelledByNavigation() {
    Fixture f;
    f.delay("unlock", 120);
    f.unlock();
    QTRY_COMPARE(f.calls("unlock"), 1);
    f.panel.hide();
    f.panel.show();
    QTRY_COMPARE(f.calls("lock"), 1);  // late unused grant was revoked
    QVERIFY(!f.session());
    QCOMPARE(f.calls("query"), 0);
  }

  void externalRelockAndTargetChangesClearSession() {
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

  void idleLeaseExpiryClearsWorkspace() {
    Fixture f;
    f.reply("unlock", R"({"mode":"synthetic","lease":"expiring","expires_in":1})");
    f.unlock();
    QTRY_VERIFY(f.session());
    QTRY_VERIFY_WITH_TIMEOUT(!f.session(), 2500);
    QVERIFY(f.panel.findChild<QLabel*>("catalogStatus")->text().contains("expired"));
  }

  void receiptReaderDoesNotUnlock() {
    Fixture f;
    const QString handle = "00000000-0000-4000-8000-000000000001";
    f.reply("receipt", R"({"schema":"receipt-v1","evidence":"observed",
      "asset_handle":"00000000-0000-4000-8000-000000000001","label":"DO NOT DISPLAY"})");
    f.panel.findChild<QTabWidget*>("catalogModes")->setCurrentIndex(1);
    f.panel.findChild<QLineEdit*>("catalogReceiptHandle")->setText(handle);
    f.panel.findChild<QPushButton*>("catalogReadReceipt")->click();
    auto* label = f.panel.findChild<QLabel*>("catalogReceipt");
    QTRY_VERIFY(label->text().contains(handle));
    QVERIFY(!label->text().contains("DO NOT DISPLAY"));
    QCOMPARE(f.calls("unlock"), 0);
    QVERIFY(!f.session());
    f.panel.hide();
    QVERIFY(label->text().isEmpty());
  }
};

QTEST_MAIN(PrivateCatalogTest)
#include "private_catalog_gui_test.moc"
