#include <QApplication>
#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QDoubleSpinBox>
#include <QElapsedTimer>
#include <QFile>
#include <QLabel>
#include <QProcess>
#include <QPushButton>
#include <QSlider>
#include <QTemporaryDir>
#include <QThread>

#include <clocale>
#include <cmath>
#include <iostream>

#include "core/theme.hpp"
#include "core/url_policy.hpp"
#include "screens/figure_lab/screen/figure_lab_screen.hpp"
#include "screens/figure_lab/view3d/synthetic_figure.hpp"
#include "screens/studio/model_editor.hpp"
#include "screens/studio/studio_workspace.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard;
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
  } while (timer.elapsed() < 10000);
  return false;
}

ApiResponse response(const QByteArray& data) {
  ApiResponse result;
  result.status = 200;
  result.ok = true;
  result.raw_body = data;
  return result;
}

bool blenderRoundTrip(const QString& blender, const QString& sent, const QString& returned) {
  QProcess process;
  process.setProcessChannelMode(QProcess::ForwardedChannels);
  process.start(blender, {"--background", "--factory-startup", "--python-exit-code", "1",
      "--python-expr", "import bpy,sys; a,b=sys.argv[-2:]; "
      "bpy.ops.wm.read_factory_settings(use_empty=True); "
      "bpy.ops.import_scene.gltf(filepath=a); "
      "assert any(o.type=='MESH' for o in bpy.context.scene.objects); "
      "bpy.ops.export_scene.gltf(filepath=b,export_format='GLB',export_yup=True)",
      "--", sent, returned});
  return process.waitForFinished(60000) && process.exitStatus() == QProcess::NormalExit &&
         process.exitCode() == 0 && QFile::exists(returned);
}
}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  const bool useBlender = app.arguments().contains("--blender");
  const auto blender = qEnvironmentVariable("STUDIO_TEST_BLENDER");
  if (useBlender && blender.isEmpty()) {
    std::cout << "Blender integration requires STUDIO_TEST_BLENDER\n";
    return 77;
  }
  std::setlocale(LC_NUMERIC, "C");
  QTemporaryDir folder;
  if (!folder.isValid()) return 1;
  const auto data = figlab_test::make_glb(figlab_test::mannequin(1.7));
  const QByteArray bytes(reinterpret_cast<const char*>(data.data()), data.size());
  ApiClient api(ApiTarget{validate_control_url("http://127.0.0.1:1").url, {}});
  studio::StudioWorkspace studio;
  studio.setProperty("theme_id", QStringLiteral("velvet"));
  studio.setStyleSheet(QString::fromStdString(stylesheet_for_theme("velvet")));
  ScreenContext ctx{};
  ctx.api = &api;
  studio.attach(ctx);
  studio.resize(1280, 900);
  studio.show();
  auto* lineup = studio.models();
  auto* editor = studio.editor();
  auto* review = editor->findChild<QPushButton*>("editReviewCard");
  auto* status = editor->findChild<QLabel*>("editStatus");
  int writes = 0;
  ApiCallback subjects;
  studio.lab()->set_transport([&](const ApiRequest& req, ApiCallback done) {
    if (req.verb != "GET") ++writes;
    if (req.path == "/figure-lab/subjects") subjects = std::move(done);
    else if (req.path.startsWith("/figure-lab/model?")) done(response(bytes));
    else done(response("{}"));
  });
  studio.activate({"studio", {{"tab", "models"}, {"id", "slate"}}});
  if (!subjects) return 1;
  subjects(response(R"({"subjects":[{"id":"slate","name":"Slate","targets":{"height_cm":170},
      "models":[{"maker":"Study","file":"one.glb","url":"/figure-lab/model?id=slate"}]}]})"));
  const auto settled = [&] {
    auto member = lineup->member("slate");
    return member && !member->pending && !member->busy && member->pose.report.mm_per_unit > 0;
  };
  if (!waitUntil(settled)) return 1;
  lineup->findChild<QCheckBox*>("modelConfirm")->click();
  CHECK(waitUntil(settled));
  studio.activate({"studio", {{"tab", "edit"}, {"id", "slate"}}});
  const auto ready = [&] { return editor->ready(); };
  if (!waitUntil(ready)) {
    std::cerr << status->text().toStdString() << "\n";
    return 1;
  }
  CHECK(editor->isVisible() && review->isEnabled());
  CHECK(editor->source().bytes == bytes && editor->source().hash == studio::sha256(bytes));
  CHECK(studio::bakeGlb(editor->source(), editor->edit()).bytes == bytes);
  CHECK(!studio::readGlb(bytes.chopped(1)).ok());
  CHECK(status->text().contains("checked"));
  const auto kept = editor->source();
  bool fail_model = false;
  studio.lab()->set_transport([&](const ApiRequest& req, ApiCallback done) {
    if (req.verb != "GET") ++writes;
    if (req.path == "/figure-lab/subjects") subjects = std::move(done);
    else if (req.path.startsWith("/figure-lab/model?")) {
      if (fail_model) {
        ApiResponse failed;
        failed.status = 500;
        failed.ok = false;
        failed.raw_body = R"({"error":"model store is down"})";
        failed.error = QStringLiteral("model store is down");
        done(failed);
      } else {
        done(response(bytes));
      }
    } else {
      done(response("{}"));
    }
  });
  fail_model = true;
  editor->activate(true);
  CHECK(waitUntil([&] { return status->text().contains("model store is down"); }));
  CHECK(editor->source().ok() && editor->source().hash == kept.hash && editor->source().bytes == kept.bytes);
  CHECK(status->text().contains("model store is down"));
  fail_model = false;
  editor->activate(true);
  CHECK(waitUntil(ready));
  studio.lab()->set_transport([&](const ApiRequest& req, ApiCallback done) {
    if (req.verb != "GET") ++writes;
    if (req.path == "/figure-lab/subjects") subjects = std::move(done);
    else if (req.path.startsWith("/figure-lab/model?")) done(response(bytes));
    else done(response("{}"));
  });
  auto* height = editor->findChild<QSlider*>("editHeight");
  auto* at = editor->findChild<QDoubleSpinBox*>("editBustAt");
  const auto centre = at->value();
  at->setValue(12);
  CHECK(!ready() && !editor->findChild<QPushButton*>("editExport")->isEnabled());
  at->setValue(centre);
  for (int i = 1010; i <= 1080; i += 10) height->setValue(i);
  editor->findChild<QSlider*>("editBustWidth")->setValue(1100);
  editor->findChild<QSlider*>("editWaistDepth")->setValue(940);
  editor->findChild<QSlider*>("editHipsWidth")->setValue(1060);
  CHECK(waitUntil(ready));
  CHECK(editor->findChild<QLabel*>("editMeasurements")->text().contains("1836"));
  editor->findChild<QPushButton*>("editRuler")->click();
  CHECK(lineup->isVisible());
  auto* confirm = lineup->findChild<QCheckBox*>("modelConfirm");
  confirm->click();
  CHECK(waitUntil(settled));
  studio.open(studio::StudioWorkspace::Edit);
  CHECK(waitUntil(ready) && status->text().contains("Provisional"));
  CHECK(height->value() == 1080 && editor->edit().profile.bands[0].width == 1.1);
  studio.open(studio::StudioWorkspace::Models);
  confirm->click();
  studio.open(studio::StudioWorkspace::Edit);
  CHECK(waitUntil([&] { return settled() && ready() && status->text().contains("checked"); }));
  CHECK(height->value() == 1080);
  auto* compare = editor->findChild<QComboBox*>("editCompare");
  CHECK(compare->currentIndex() == 0);
  compare->setCurrentIndex(1);
  const auto shots = qEnvironmentVariable("STUDIO_TEST_SHOTS");
  if (!shots.isEmpty()) {
    QDir().mkpath(shots);
    QElapsedTimer timer;
    timer.start();
    waitUntil([&] { return timer.elapsed() >= 450; });
    CHECK(studio.grab().save(shots + "/edit.png"));
  }
  const auto path = folder.filePath("model.glb");
  editor->exportTo(path, false);
  CHECK(waitUntil(ready));
  auto output = studio::openGlb(path);
  if (!output.ok()) {
    std::cerr << status->text().toStdString() << "\n";
    return 1;
  }
  CHECK(std::abs(output.mesh->height - 1.836) < 0.00001);
  CHECK(output.hash != editor->source().hash && editor->source().bytes == bytes);
  CHECK(output.mesh->triangle_count() == editor->source().mesh->triangle_count());
  CHECK(!studio::saveNewGlb(path, editor->source()).isEmpty());
  CHECK(studio::openGlb(path).hash == output.hash);
  editor->findChild<QComboBox*>("editTask")->setCurrentIndex(1);
  editor->exportTo(folder.path(), true);
  CHECK(waitUntil(ready));
  const auto sent = editor->handoff();
  CHECK(sent.task.contains("prop") && sent.digest == output.hash && sent.error.isEmpty());
  const auto dir = QFileInfo(sent.path).absoluteDir();
  QFile instructions(dir.filePath("README.md"));
  CHECK(instructions.open(QIODevice::ReadOnly) && instructions.readAll().contains(sent.digest.toUtf8()));
  const auto returned = dir.filePath("return.glb");
  CHECK(!studio::readReturn(sent, path).ok());
  if (useBlender) {
    if (!blenderRoundTrip(blender, sent.path, returned)) return 1;
  } else {
    // Synthetic file handoff only. The separate Blender test exercises the DCC.
    if (!QFile::copy(sent.path, returned)) return 1;
  }
  const auto read = studio::readReturn(sent, returned);
  CHECK(read.ok() && std::abs(read.mesh->height - output.mesh->height) < 0.0001);
  editor->openLocal(returned, true);
  CHECK(waitUntil(ready));
  CHECK(editor->source().hash == read.hash && !review->isEnabled());
  CHECK(editor->edit().profile.is_identity());
  height->setValue(980);
  CHECK(waitUntil(ready));
  CHECK(studio::bakeGlb(editor->source(), editor->edit()).ok());
  editor->findChild<QPushButton*>("editReset")->click();
  CHECK(waitUntil(ready) && editor->edit().profile.is_identity());
  QFile altered(sent.path);
  CHECK(altered.open(QIODevice::Append) && altered.write("!") == 1);
  altered.close();
  CHECK(!studio::readReturn(sent, returned).ok());
  CHECK(writes == 0);
  std::cout << failures << " editor failures\n";
  return failures ? 1 : 0;
}
