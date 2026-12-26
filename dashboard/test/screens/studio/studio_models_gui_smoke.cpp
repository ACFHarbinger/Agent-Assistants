#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QListWidget>
#include <QMouseEvent>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QTableWidget>
#include <QThread>

#include <clocale>
#include <iostream>

#include "core/theme.hpp"
#include "core/url_policy.hpp"
#include "screens/figure_lab/screen/figure_lab_screen.hpp"
#include "screens/figure_lab/view3d/synthetic_figure.hpp"
#include "screens/studio/model_lineup.hpp"
#include "screens/studio/studio_workspace.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard;
namespace fl = rp::dashboard::figure_lab;
namespace {
int failures = 0;
#define CHECK(test) do { if (!(test)) { std::cerr << __LINE__ << " failed " #test "\n"; ++failures; } } while (false)

bool waitUntil(const std::function<bool()>& ready) {
  QElapsedTimer timer;
  timer.start();
  do {
    QApplication::processEvents();
    if (ready()) return true;
    QThread::msleep(5);
  } while (timer.elapsed() < 8000);
  return false;
}

ApiResponse response(const QByteArray& data) {
  ApiResponse result;
  result.status = 200;
  result.ok = true;
  result.raw_body = data;
  return result;
}

QByteArray sample(double height) {
  const auto glb = figlab_test::make_glb(figlab_test::mannequin(height));
  return QByteArray(reinterpret_cast<const char*>(glb.data()), glb.size());
}

const char* subjects = R"({"subjects":[
  {"id":"slate","name":"Slate","targets":{"height_cm":170},"models":[
    {"maker":"Study","file":"one.glb","url":"/figure-lab/model?id=slate"},
    {"maker":"Study","file":"two.glb","url":"/figure-lab/model?id=late"},
    {"maker":"Study","file":"three.glb","url":"/figure-lab/model?id=other"}]},
  {"id":"fern","name":"Fern","targets":{"height_cm":155},"models":[
    {"maker":"Study","file":"one.glb","url":"/figure-lab/model?id=fern"}]},
  {"id":"missing","name":"Uncalibrated","targets":{},"models":[
    {"maker":"Study","file":"unknown.glb","url":"/figure-lab/model?id=missing"}]},
  {"id":"bad","name":"Incomplete","targets":{},"models":[
    {"maker":"Study","file":"invalid.glb","url":"/figure-lab/model?id=bad"}]},
  {"id":"empty","name":"No mesh","targets":{}}]})";
}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");
  const auto shots = qEnvironmentVariable("STUDIO_TEST_SHOTS");
  if (!shots.isEmpty()) QDir().mkpath(shots);
  ApiClient api(ApiTarget{validate_control_url("http://127.0.0.1:1").url, {}});
  studio::StudioWorkspace studio;
  studio.setProperty("theme_id", QStringLiteral("velvet"));
  studio.setStyleSheet(QString::fromStdString(stylesheet_for_theme("velvet")));
  ScreenContext ctx{};
  ctx.api = &api;
  studio.attach(ctx);
  studio.resize(1240, 860);
  studio.show();
  auto* lineup = studio.models();
  auto* stage = lineup->findChild<studio::ModelStage*>();
  auto* table = lineup->findChild<QTableWidget*>("modelDeltas");
  auto* variant = lineup->findChild<QComboBox*>("modelVariant");
  auto* camera = lineup->findChild<QComboBox*>("modelCamera");
  auto* overlay = lineup->findChild<QComboBox*>("modelOverlay");
  auto* zoom = lineup->findChild<QComboBox*>("modelZoom");
  auto* reference = lineup->findChild<QComboBox*>("modelReference");
  auto* station = lineup->findChild<QComboBox*>("modelStation");
  auto* confirm = lineup->findChild<QCheckBox*>("modelConfirm");
  auto* headwear = lineup->findChild<QSpinBox*>("modelHeadwear");
  auto* heel = lineup->findChild<QSpinBox*>("modelHeel");
  auto* mark = lineup->findChild<QSpinBox*>("modelMark");
  const auto first = sample(1.7), second = sample(1.55), other = sample(1.82);
  int writes = 0, requests = 0;
  bool use_files = false;
  ApiCallback late, cards;
  studio.lab()->set_transport([&](const ApiRequest& req, ApiCallback done) {
    if (req.verb != "GET") ++writes;
    if (req.path == "/figure-lab/subjects") {
      cards = std::move(done);
    } else if (req.path.startsWith("/figure-lab/model?")) {
      ++requests;
      if (req.path.endsWith("=late")) {
        late = std::move(done);
      } else if (use_files) {
        QFile f(QString::fromLocal8Bit(argv[req.path.endsWith("fern") ? 2 : 1]));
        CHECK(f.open(QIODevice::ReadOnly));
        done(response(f.readAll()));
      } else if (req.path.endsWith("bad")) {
        done(response("no GLB"));
      } else {
        done(response(req.path.endsWith("fern") ? second : req.path.endsWith("other") ? other : first));
      }
    } else {
      done(response("{}"));
    }
  });
  const auto ready = [&](const QString& id) {
    auto m = lineup->member(id);
    return m && !m->pending && !m->busy;
  };
  const auto settle = [&] { return waitUntil([&] { return ready("slate") && ready("fern"); }); };
  const auto shot = [&](const QString& file) {
    if (shots.isEmpty()) return;
    QElapsedTimer timer;
    timer.start();
    waitUntil([&] { return timer.elapsed() >= (use_files ? 900 : 250); });
    CHECK(studio.grab().save(shots + "/" + file + ".png"));
  };
  studio.activate({"studio", {{"tab", "models"}, {"ids", "slate,fern"}}});
  CHECK(cards);
  if (!cards) return 1;
  std::exchange(cards, {})(response(subjects));
  CHECK(settle());
  CHECK(lineup->isVisible() && table->columnCount() == 2 && requests == 2);
  if (table->columnCount() != 2 || !ready("slate") || !ready("fern")) return 1;
  CHECK(!table->item(0, 0)->data(Qt::UserRole).isValid());
  confirm->click();
  CHECK(settle());
  CHECK(table->item(0, 0)->data(Qt::UserRole).toInt() == 1700);
  studio.lab()->request_subject("fern");
  confirm->click();
  CHECK(settle());
  CHECK(table->item(0, 1)->data(Qt::UserRole + 1).toInt() == -150);
  reference->setCurrentIndex(1);
  CHECK(table->item(0, 0)->data(Qt::UserRole + 1).toInt() == 150);
  CHECK(table->rowCount() == 25);
  reference->setCurrentIndex(0);
  studio.lab()->request_subject("slate");
  station->setCurrentIndex(station->findData(int(fl::Station::Eyes)));
  mark->setValue(1607);
  lineup->findChild<QPushButton*>("modelSetLine")->click();
  CHECK(settle());
  CHECK(table->item(1, 0)->data(Qt::UserRole).toInt() == 1607);
  CHECK(!table->item(1, 1)->data(Qt::UserRole + 1).isValid());
  lineup->findChild<QPushButton*>("modelResetLine")->click();
  CHECK(settle() && !table->item(1, 0)->data(Qt::UserRole).isValid());
  station->setCurrentIndex(station->findData(int(fl::Station::Bust)));
  overlay->setCurrentIndex(int(studio::Overlay::Contour));
  shot("pair");
  camera->setCurrentIndex(1);
  CHECK(lineup->findChild<QSpinBox*>("modelYaw")->value() == 90);
  camera->setCurrentIndex(2);
  CHECK(lineup->findChild<QSpinBox*>("modelYaw")->value() == 180);
  camera->setCurrentIndex(3);
  CHECK(lineup->findChild<QSpinBox*>("modelYaw")->value() == 45);
  zoom->setCurrentIndex(4);
  CHECK(stage->verticalScrollBar()->maximum() > 0);
  zoom->setCurrentIndex(0);
  lineup->findChild<QPushButton*>("modelPin")->click();
  CHECK(overlay->currentIndex() == int(studio::Overlay::Before));
  headwear->setValue(50);
  heel->setValue(10);
  CHECK(settle() && !confirm->isChecked());
  confirm->click();
  CHECK(settle());
  CHECK(table->item(0, 0)->data(Qt::UserRole + 1).toInt() == -60);
  CHECK(!table->item(0, 1)->data(Qt::UserRole + 1).isValid());
  variant->setCurrentIndex(1);
  CHECK(late);
  variant->setCurrentIndex(2);
  CHECK(settle());
  if (late) std::exchange(late, {})(response(first));
  confirm->click();
  CHECK(settle());
  CHECK(table->item(0, 0)->data(Qt::UserRole + 1).toInt() == 120);
  shot("ghost");
  const auto point = QPointF(stage->viewport()->width() * 0.3, stage->viewport()->height() * 0.42);
  const auto click = [&] {
    QMouseEvent event(QEvent::MouseButtonDblClick, point, stage->viewport()->mapToGlobal(point),
                      Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(stage->viewport(), &event);
  };
  click();
  CHECK(settle());
  CHECK(lineup->member("slate")->pose.marks.height[int(fl::Station::Bust)].has_value());
  station->setCurrentIndex(station->findData(int(fl::Station::Crown)));
  click();
  CHECK(settle() && headwear->value() > 0 && !confirm->isChecked());
  lineup->findChild<QPushButton*>("modelResetLine")->click();
  CHECK(settle() && headwear->value() == 0);
  station->setCurrentIndex(station->findData(int(fl::Station::Bust)));
  lineup->findChild<QPushButton*>("modelAll")->click();
  CHECK(waitUntil([&] { return ready("bad") && ready("missing"); }));
  CHECK(table->columnCount() == 4 && !lineup->member("empty"));
  CHECK(!lineup->member("bad")->pose.mesh && !lineup->member("bad")->status.isEmpty());
  CHECK(!table->item(5, 2)->data(Qt::UserRole).isValid());
  CHECK(lineup->member("missing")->status.contains("scale"));
  studio.resize(870, 630);
  overlay->setCurrentIndex(int(studio::Overlay::Silhouette));
  shot("compact");
  lineup->findChild<QPushButton*>("modelClear")->click();
  CHECK(table->columnCount() == 0);
  if (argc == 3 && !shots.isEmpty()) {
    use_files = true;
    studio.resize(1240, 860);
    studio.lab()->reload();
    if (!cards) return 1;
    std::exchange(cards, {})(response(subjects));
    studio.activate({"studio", {{"tab", "models"}, {"ids", "slate,fern"}}});
    CHECK(settle());
    camera->setCurrentIndex(0);
    table->scrollToItem(table->item(5, 0), QAbstractItemView::PositionAtTop);
    shot("mesh-fixture");
  }
  CHECK(writes == 0);
  std::cout << failures << " 3D lineup failures\n";
  return failures ? 1 : 0;
}
