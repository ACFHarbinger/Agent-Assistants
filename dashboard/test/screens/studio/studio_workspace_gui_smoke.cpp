#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QJsonDocument>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSlider>
#include <QTabBar>
#include <QThread>

#include <clocale>
#include <iostream>

#include "core/url_policy.hpp"
#include "core/theme.hpp"
#include "screens/cast/cast_screen.hpp"
#include "screens/figure_lab/canvas2d/figure_canvas2d.hpp"
#include "screens/figure_lab/screen/figure_lab_panes.hpp"
#include "screens/figure_lab/view3d/synthetic_figure.hpp"
#include "screens/studio/art_lineup.hpp"
#include "screens/studio/studio_screen.hpp"
#include "screens/studio/studio_workspace.hpp"
#include "support/isolated_settings.hpp"
#include "ui/frame/layout_store.hpp"

using namespace rp::dashboard;
namespace fl = rp::dashboard::figure_lab;
namespace {
int failures = 0;
#define CHECK(expr) do { if (!(expr)) { std::cerr << __LINE__ << " failed " #expr << '\n'; ++failures; } } while (false)

bool waitFor(const std::function<bool()>& ready) {
  QElapsedTimer timer;
  timer.start();
  do {
    QApplication::processEvents();
    if (ready()) return true;
    QThread::msleep(5);
  } while (timer.elapsed() < 4000);
  return false;
}

QByteArray conceptPng(bool second) {
  QImage image(480, 900, QImage::Format_ARGB32_Premultiplied);
  image.fill(Qt::transparent);
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing);
  const QColor jacket = second ? QColor(207, 135, 57) : QColor(45, 154, 168);
  p.setPen(QPen(jacket.darker(), 3));
  p.setBrush(jacket.lighter(155));
  p.drawEllipse(QRect(190, 36, 100, 104));
  p.setBrush(jacket.darker(150));
  p.drawRoundedRect(201, 76, 78, 16, 7, 7);
  for (const int side : {-1, 1}) {
    p.drawRoundedRect(215 + 40 * side, 435, 50, 429, 17, 17);
    p.drawRoundedRect(215 + 118 * side, 160, 50, 286, 21, 21);
  }
  p.setBrush(jacket);
  p.drawPolygon(QPolygon{{149, 153}, {331, 153}, {295, 340}, {325, 452}, {155, 452}, {185, 340}});
  p.setBrush(jacket.lighter(130));
  p.drawRoundedRect(179, 336, 122, 18, 5, 5);
  p.end();
  QBuffer buffer;
  buffer.open(QIODevice::WriteOnly);
  image.save(&buffer, "PNG");
  return buffer.data();
}

ApiResponse response(int status, const QByteArray& data) {
  ApiResponse result;
  result.status = status;
  result.ok = status == 200;
  result.raw_body = data;
  return result;
}

void drag(fl::FigureCanvas2D* canvas, double from, double to) {
  const auto start = canvas->imageToWidget({105, from});
  const auto end = canvas->imageToWidget({105, to});
  for (const auto type : {QEvent::MouseButtonPress, QEvent::MouseMove, QEvent::MouseButtonRelease}) {
    const auto at = type == QEvent::MouseButtonPress ? start : end;
    QMouseEvent event(type, at, canvas->mapToGlobal(at),
                      type == QEvent::MouseMove ? Qt::NoButton : Qt::LeftButton,
                      type == QEvent::MouseButtonRelease ? Qt::NoButton : Qt::LeftButton, Qt::NoModifier);
    QApplication::sendEvent(canvas, &event);
  }
}
}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");
  const auto shots = qEnvironmentVariable("STUDIO_TEST_SHOTS");
  if (!shots.isEmpty()) QDir().mkpath(shots);
  const auto png = conceptPng(false), other = conceptPng(true);
  const auto glb = figlab_test::make_glb(figlab_test::mannequin());
  ApiClient api(ApiTarget{validate_control_url("http://127.0.0.1:1").url, {}});
  studio::StudioWorkspace studio;
  studio.setProperty("theme_id", QStringLiteral("velvet"));
  studio.setStyleSheet(QString::fromStdString(stylesheet_for_theme("velvet")));
  ScreenContext ctx{};
  ctx.api = &api;
  studio.attach(ctx);
  studio.resize(1216, 810);
  studio.show();
  auto* lab = studio.lab();
  auto* canvas = lab->pane2d()->canvas();
  bool stale = false, safeRequested = false;
  int writes = 0;
  ApiCallback deliver;
  lab->set_transport([&](const ApiRequest& req, ApiCallback done) {
    if (req.path == "/figure-lab/subjects") {
      deliver = std::move(done);
    } else if (req.verb == "POST") {
      CHECK(req.path == "/figure-lab/landmarks");
      ++writes;
      done(response(200, req.body));
    } else if (req.path.startsWith("/cast/art")) {
      safeRequested |= req.path.contains("safe=1");
      done(response(200, req.path.contains("id=amber") ? other : png));
    } else if (req.path.startsWith("/figure-lab/model")) {
      done(response(200, QByteArray(reinterpret_cast<const char*>(glb.data()), glb.size())));
    } else if (req.path.startsWith("/figure-lab/landmarks") && req.path.contains("id=amber")) {
      done(response(200, stale ?
          R"({"frame":{"centre_x":240,"crown_y":36,"floor_y":864},"stale":true,"image_size":{"width":550,"height":920},"placed":["crown","floor"]})" :
          R"({"frame":{"centre_x":240,"crown_y":36,"floor_y":864},"bands":{"bust":0.72,"waist":0.62,"hips":0.52},"placed":["crown","floor"]})"));
    } else {
      done(response(404, "{}"));
    }
  });
  studio.castView()->set_transport([](const ApiRequest&, ApiCallback done) {
    done(response(404, "{}"));
  });
  const QByteArray subjects = R"({"subjects":[
    {"id":"teal","name":"Teal","targets":{"height_cm":180,"bust":"medium"},
     "concepts":[{"form":"base","lock":0,"art_url":"/cast/art?id=teal&index=0"},
                 {"form":"base","lock":1,"art_url":"/cast/art?id=teal&index=1"}],
     "models":[{"maker":"test","file":"fixture.glb","url":"/figure-lab/model?id=teal"}]},
    {"id":"amber","name":"Amber","targets":{"height_cm":150},
     "concepts":[{"form":"base","lock":0,"art_url":"/cast/art?id=amber&index=0"}]},
    {"id":"blank","name":"Empty card","targets":{},"concepts":[]}
  ]})";
  const auto supply = [&] {
    CHECK(bool(deliver));
    if (deliver) std::exchange(deliver, {})(response(200, subjects));
    QApplication::processEvents();
  };
  studio.activate({"studio", {{"id", "teal"}}});
  CHECK(lab->pending_subject() == "teal");
  supply();
  CHECK(lab->current_id() == "teal" && canvas->hasImage());
  CHECK(studio.findChild<QComboBox*>("studioSubject")->currentData() == "teal");
  auto* diff = studio.findChild<QLabel*>("studioHeightDiff");
  auto* units = studio.findChild<QLabel*>("studioHeadUnits");
  auto* overlay = studio.findChild<QCheckBox*>("studioSilhouette");
  auto* confirm = studio.findChild<QPushButton*>("studioConfirmFrame");
  CHECK(diff && units && overlay && confirm);
  if (!diff || !units || !overlay || !confirm) return 1;
  confirm->click();
  drag(canvas, canvas->artGuides().row(fl::Guide::Chin, canvas->landmarks().frame), 140);
  drag(canvas, canvas->artGuides().row(fl::Guide::Eyes, canvas->landmarks().frame), 84);
  drag(canvas, canvas->artGuides().row(fl::Guide::Knees, canvas->landmarks().frame), 640);
  CHECK(waitFor([&] { return units->text().contains("7.96"); }));
  CHECK(canvas->artGuides().marks[0] && canvas->artGuides().marks[2]);
  canvas->autoFitAllEdges();
  const auto before = canvas->image();
  overlay->click();
  CHECK(waitFor([&] { return canvas->hasSilhouette(); }));
  lab->height_slider()->setValue(960);
  lab->band_slider(fl::Band::Waist, false)->setValue(1120);
  canvas->renderPreviewNow();
  CHECK(!canvas->previewImage().isNull() && canvas->image() == before && canvas->ghost());
  CHECK(waitFor([&] { return diff->text().contains("-7.2") && diff->text().contains("outside"); }));
  studio.findChild<QDoubleSpinBox*>("studioTolerance")->setValue(5);
  CHECK(diff->text().contains("within"));
  CHECK(lab->pane3d()->profile().is_identity());
  if (!shots.isEmpty()) CHECK(studio.grab().save(shots + "/measure.png"));
  lab->height_slider()->setValue(1100);
  canvas->renderPreviewNow();
  const auto taller = canvas->previewImage();
  CHECK(taller.height() > before.height());
  CHECK(qAlpha(taller.pixel(taller.width() / 2, 60)) > 0);
  lab->reset_profile();
  canvas->renderPreviewNow();
  CHECK(canvas->previewImage().isNull() && canvas->image() == before);

  studio.activate({"studio", {{"ids", "teal,amber"}, {"tab", "lineup"}}});
  auto* lineup = studio.lineup();
  CHECK(lineup->members().size() == 2);
  CHECK(waitFor([&] { return lineup->entry("amber") && lineup->entry("amber")->frame.has_value(); }));
  CHECK(lineup->entry("teal")->frame.has_value());
  CHECK(writes == 1);
  if (!shots.isEmpty()) CHECK(studio.grab().save(shots + "/lineup.png"));
  studio.open(studio::StudioWorkspace::Cast);
  CHECK(studio.castView()->selected_id() == "teal");
  studio.castView()->select_character("amber");
  CHECK(lab->current_id() == "amber");
  CHECK(!canvas->hasSilhouette());
  studio.open(studio::StudioWorkspace::Boards);
  CHECK(studio.findChild<QLineEdit*>("studioBoardFilter")->text() == "amber");
  studio.boards()->asset_selected("teal_portrait");
  CHECK(lab->current_id() == "teal");
  studio.open(studio::StudioWorkspace::Compare);
  CHECK(lab->tabs()->tabBar()->isVisible());
  studio.open(studio::StudioWorkspace::Measure);
  CHECK(canvas->artGuides().marks[1].has_value());
  lab->choose_concept(1);
  CHECK(!canvas->artGuides().marks[1].has_value());
  lab->choose_concept(0);
  CHECK(canvas->artGuides().marks[1].has_value());
  lab->set_side(true);
  CHECK(!canvas->artGuides().marks[1].has_value());
  lab->set_side(false);
  CHECK(canvas->artGuides().marks[1].has_value());
  studio.resize(870, 630);
  QApplication::processEvents();
  if (!shots.isEmpty()) CHECK(studio.grab().save(shots + "/compact.png"));
  stale = true;
  lab->reload();
  supply();
  studio.open(studio::StudioWorkspace::Lineup);
  CHECK(waitFor([&] { return lineup->entry("amber")->note.contains("Stale"); }));
  CHECK(!lineup->entry("amber")->frame.has_value());
  studio.activate({"studio", {{"id", "blank"}}});
  CHECK(lab->current_id() == "blank" && !canvas->hasImage() && !canvas->hasSilhouette());
  common::LayoutStore::save_filter_bool("atlas", "safe_share", true);
  studio.activate({"studio", {{"id", "teal"}}});
  supply();
  CHECK(safeRequested && lab->concept_may_be_masked());
  confirm->click();
  studio.deactivate();
  CHECK(writes == 1);
  std::cout << "Studio checks failed " << failures << '\n';
  return failures ? 1 : 0;
}
