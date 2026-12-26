#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QJsonArray>
#include <QLabel>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QSpinBox>

#include <clocale>
#include <iostream>

#include "core/theme.hpp"
#include "screens/studio/card_review.hpp"
#include "screens/studio/studio_glb.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard;
namespace {
int failures = 0;
#define CHECK(test) do { if (!(test)) { std::cerr << __LINE__ << " failed " #test "\n"; ++failures; } } while (false)

ApiResponse response(const QByteArray& data, int status = 200) {
  ApiResponse result;
  result.status = status;
  result.ok = status == 200;
  result.raw_body = data;
  return result;
}
QByteArray json(const QJsonObject& value) {
  return QJsonDocument(value).toJson(QJsonDocument::Compact);
}
}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");
  const auto current = studio::sha256("old"), proposed = studio::sha256("new");
  const auto art = studio::sha256("lock");
  const QString path = "cast/slate.md";
  const QString diff = "--- a/cast/slate.md\n+++ b/cast/slate.md\n@@ -5,2 +5,2 @@\n"
                       "-  height_cm: 170\n-  build: slim\n+  height_cm: 180\n+  build: athletic\n";
  const QJsonObject stats{{"height_cm", 170}, {"build", "slim"}, {"other", 9}};
  const QJsonObject lock{{"path", "lock.png"}, {"sha256", art}};
  const QJsonObject front{{"id", "slate"}, {"stats", stats}, {"notes", "untouched"},
                          {"art", QJsonObject{{"locks", QJsonArray{lock}}}}};
  const auto schema = QJsonDocument::fromJson(R"({"$defs":{"stats":{"properties":{
      "height_cm":{"minimum":130,"maximum":211},"build":{"enum":["slim","athletic"]},
      "bust":{"enum":["unset","medium"]},"height_class":{"enum":["tall"]}}}}})").object();
  studio::CardSource selected{"slate", "/figure-lab/model?id=slate", studio::sha256("mesh"), 1802.0};
  int saves = 0, signalsReceived = 0, artReads = 0, modelReads = 0;
  bool badArt = false, badModel = false, changedDiff = false, conflict = false, hold = false;
  QString role = "overseer", account = "reviewer", disk = current;
  QJsonObject seen;
  ApiCallback delayed;
  const auto transport = [&](const ApiRequest& req, ApiCallback done) {
    const auto body = QJsonDocument::fromJson(req.body).object();
    const auto cast = [&](const QJsonObject& obj) {
      done(response(json({{"ok", true}, {"data", obj}})));
    };
    if (req.path == "/cast/cards") {
      cast({{"cards", QJsonArray{QJsonObject{{"id", "slate"}, {"path", path}}}}});
    } else if (req.path == "/cast/card?path=cast%2Fslate.md") {
      cast({{"id", "slate"}, {"path", path}, {"sha256", current},
            {"front_matter", front}, {"schema", schema}});
    } else if (req.path == "/cast/card/diff") {
      CHECK(req.verb == "POST" && body["path"] == path);
      seen = body["front_matter"].toObject();
      cast({{"path", path}, {"valid", true}, {"errors", QJsonArray{}}, {"unchanged", false},
            {"current_sha256", disk}, {"proposed_sha256", proposed},
            {"diff", changedDiff ? diff + "changed" : diff}});
    } else if (req.path == selected.url) {
      ++modelReads;
      if (hold) delayed = std::move(done);
      else done(response(badModel ? "other" : "mesh"));
    } else if (req.path == "/cast/art?id=slate&index=0") {
      ++artReads;
      done(response(badArt ? "moved" : "lock"));
    } else if (req.path == "/health") {
      const QJsonObject who{{"name", account}, {"role", role}};
      const QJsonObject session{{"accounts_initialized", true}, {"account", who}};
      done(response(json({{"ok", true}, {"service", "ca-control"}, {"session", session}})));
    } else if (req.path == "/cast/card/save") {
      ++saves;
      CHECK(req.verb == "POST" && body["path"] == path && body["expected_sha256"] == current);
      CHECK(body["front_matter"].toObject() == seen);
      if (conflict) done(response("{}", 409));
      else cast({{"path", path}, {"written", true}, {"sha256", proposed}, {"diff", diff}});
    } else {
      std::cerr << "Unexpected route " << req.path.toStdString() << "\n";
      ++failures;
    }
  };
  studio::CardReview review(selected, transport);
  review.setStyleSheet(QString::fromStdString(stylesheet_for_theme("velvet")));
  QObject::connect(&review, &studio::CardReview::saved, [&] { ++signalsReceived; });
  review.show();
  review.load();
  auto* height = review.findChild<QSpinBox*>("targetHeight");
  auto* build = review.findChild<QComboBox*>("targetBuild");
  auto* preview = review.findChild<QPushButton*>("targetPreview");
  auto* apply = review.findChild<QPushButton*>("targetApply");
  auto* confirm = review.findChild<QCheckBox*>("targetConfirm");
  auto* status = review.findChild<QLabel*>("targetStatus");
  auto* text = review.findChild<QPlainTextEdit*>("targetDiff");
  CHECK(height->value() == 180 && height->maximum() == 211);
  CHECK(!apply->isEnabled() && build->count() == 2);
  build->setCurrentIndex(1);
  role = "viewer";
  preview->click();
  CHECK(text->toPlainText() == diff && !confirm->isEnabled());
  auto expected = front;
  auto adjusted = stats;
  adjusted["height_cm"] = 180;
  adjusted["build"] = "athletic";
  expected["stats"] = adjusted;
  CHECK(seen == expected);
  role = "overseer";
  disk = proposed;
  preview->click();
  CHECK(!confirm->isEnabled() && status->text().contains("SHA-256"));
  disk = current;
  badModel = true;
  preview->click();
  CHECK(!confirm->isEnabled() && status->text().contains("Model"));
  badModel = false;
  hold = true;
  preview->click();
  height->setValue(179);
  if (!delayed) return 1;
  delayed(response("mesh"));
  CHECK(!confirm->isEnabled() && text->toPlainText().isEmpty());
  hold = false;
  height->setValue(180);
  const auto approve = [&] {
    preview->click();
    CHECK(confirm->isEnabled() && !apply->isEnabled());
    confirm->click();
    CHECK(apply->isEnabled());
  };
  approve();
  account = "other";
  apply->click();
  CHECK(saves == 0 && !apply->isEnabled() && !confirm->isEnabled());
  approve();
  badArt = true;
  apply->click();
  CHECK(saves == 0 && status->text().contains("mismatch"));
  badArt = false;
  approve();
  changedDiff = true;
  apply->click();
  CHECK(saves == 0 && !apply->isEnabled());
  changedDiff = false;
  approve();
  conflict = true;
  apply->click();
  CHECK(saves == 1 && !signalsReceived && status->text().contains("409"));
  conflict = false;
  account = "reviewer";
  modelReads = artReads = 0;
  review.load();
  build->setCurrentIndex(1);
  approve();
  CHECK(review.findChild<QPlainTextEdit*>("targetHashes")->toPlainText().contains(art));
  const auto shots = qEnvironmentVariable("STUDIO_TEST_SHOTS");
  if (!shots.isEmpty()) {
    QDir().mkpath(shots);
    QApplication::processEvents();
    CHECK(review.grab().save(shots + "/card.png"));
  }
  apply->click();
  apply->click();
  CHECK(saves == 2 && signalsReceived == 1 && !apply->isEnabled());
  CHECK(artReads == 2 && modelReads == 2 && seen == expected);

  selected.heightMm.reset();
  studio::CardReview unconfirmed(selected, transport);
  unconfirmed.load();
  CHECK(!unconfirmed.findChild<QSpinBox*>("targetHeight")->isEnabled());
  unconfirmed.findChild<QPushButton*>("targetPreview")->click();
  CHECK(unconfirmed.findChild<QLabel*>("targetStatus")->text().contains("No card targets"));
  std::cout << failures << " card review failures\n";
  return failures ? 1 : 0;
}
