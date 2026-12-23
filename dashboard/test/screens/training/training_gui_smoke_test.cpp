// Offscreen GUI smoke for the native dashboard Training screen (#229).
#include "screens/training/training_screen.hpp"

#include <QApplication>
#include <QTcpServer>
#include <QTcpSocket>
#include <QTest>
#include <QTemporaryDir>
#include "ui/charts/run_curves.hpp"
#include <clocale>
#include <iostream>
#include "support/host_repo.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::training;

namespace {

bool fail(const QString& what) {
  std::cerr << "FAIL: " << what.toStdString() << "\n";
  return false;
}

QDialog* run_dialog() {
  for (auto* widget : QApplication::topLevelWidgets())
    if (widget->windowTitle().startsWith("Run details")) return qobject_cast<QDialog*>(widget);
  return nullptr;
}

// The app reads the recorded runs that host/test/test_run_projector.py reads, and must give each
// the same format and status. A standalone checkout has no such runs.
bool recorded_runs_agree_with_the_command_line() {
  using namespace rp::dashboard::records;
  const auto found = rp::dashboard::test::host_file("host/test/fixtures/run_records/expected.json");
  if (found.empty()) {
    std::cout << "SKIPPED: the host's recorded runs (host/test/fixtures/run_records) are not here\n";
    return true;
  }
  QFile file(QString::fromStdString(found.string()));
  if (!file.open(QIODevice::ReadOnly)) return fail("cannot read " + file.fileName());
  const auto expected = QJsonDocument::fromJson(file.readAll()).object();
  const auto words = expected["status_words"].toObject();
  for (auto it = words.begin(); it != words.end(); ++it)
    for (const auto& word : it.value().toArray())
      if (status_word(word) != it.key()) return fail(word.toString() + " is not " + it.key());
  if (!status_word("no such word").isEmpty()) return fail("an unknown word has a status");
  const auto runs = expected["runs"].toArray();
  if (runs.size() < 10) return fail("expected ten recorded runs or more");
  for (const QJsonValue row : runs) {
    const auto folder = row["folder"].toString();
    const auto path = QFileInfo(file).path() + "/" + folder + "/" + row["open"].toString();
    const auto run = read_run(path);
    const auto record = project(run);
    if (record.kind != row["kind"].toString() || record.status != row["status"].toString())
      return fail(folder + " reads " + record.kind + " " + record.status);
    if (record.summary() != project(read_run(path)).summary()) return fail(folder + " reads differently twice");
    // A trial is shown with the status of its study, whatever its own is.
    const int trials = run.docs["trials"].toArray().size();
    if ((trials == 2) != (record.kind == "hpo")) return fail(folder + " has the wrong trials");
    for (int i = 0; i < trials; ++i) {
      const auto trial = project(with_trial(run, i));
      if (trial.status != record.status || !trial.summary().contains("this trial: ok"))
        return fail(folder + " trial reads " + trial.summary());
    }
  }
  std::cout << "recorded runs: " << runs.size() << " agree with the command line\n";
  return true;
}

// Every value a config saves is in the view, wherever the config keeps it.
bool shows_every_value(const rp::dashboard::records::Record& record, const QJsonValue& saved, const QString& name = {}) {
  if (saved.isObject()) {
    const auto object = saved.toObject();
    for (auto it = object.begin(); it != object.end(); ++it)
      if (!shows_every_value(record, it.value(), name + "/" + it.key())) return false;
    return true;
  }
  if (saved.isArray()) {
    for (const auto& item : saved.toArray())
      if (!shows_every_value(record, item, name)) return false;
    return true;
  }
  const auto text = saved.toVariant().toString();
  return (record.summary() + "\n" + record.settings.join("\n")).contains(text) ||
         fail(record.id + " hides " + name + " " + text);
}

// The settings shown are the ones the run saved, and a setting it did not save reads unknown.
bool views_show_the_saved_settings() {
  using namespace rp::dashboard::records;
  const auto bar = [](const Record& r) {
    return QStringList{r.model, r.adapters, r.sampler, r.steps, r.guidance, r.seed}.join(" | ");
  };
  const QString none = "unknown";
  const auto fixtures = rp::dashboard::test::host_file("host/test/fixtures/run_records");
  if (!fixtures.empty()) {
    const auto root = QString::fromStdString(fixtures.string()) + "/";
    const QMap<QString, QString> expected{
        {"style_lab/complete/summary.json",
         "demo_sdxl.safetensors | demo_figure.safetensors × 1, demo_ink.safetensors × 0.85 | euler_ancestral | 28 | 3.5 | 101, 202"},
        {"style_lab/partial/run_meta.json", "demo_sdxl.safetensors | none | euler | 20 | unknown | 7"},
        {"style_lab/unsummarised/config.json", "unknown | unknown | unknown | unknown | 5 | 1"},
        {"workbench/complete/run.json", "demo_sdxl | unknown | unknown | 40 | unknown | 5"},
        {"workbench/partial/run.json", "unknown | unknown | unknown | unknown | unknown | 6"},
        {"hpo/partial/study.json", "unknown | unknown | unknown | unknown | unknown | 11, 12"},
        {"lora_train/complete/meta.json", "demo_sdxl | unknown | unknown | 100 | unknown | 3"},
        {"paper_bench/complete/result.json", "unknown | unknown | unknown | unknown | unknown | 0, 1"},
        {"paper_bench/partial/records.jsonl", "unknown | unknown | unknown | unknown | unknown | 0, 1"}};
    for (auto it = expected.begin(); it != expected.end(); ++it) {
      const auto run = read_run(root + it.key());
      const auto record = project(run);
      if (bar(record) != it.value()) return fail(it.key() + " shows " + bar(record));
      if (!shows_every_value(record, run.docs["config"])) return false;
    }
    const auto style = project(read_run(root + "style_lab/complete/summary.json"));
    // The two saved configs name different adapters. The view says so and keeps to config.json.
    if (style.notes.size() != 1 || !style.notes[0].contains("workflow_defaults.loras, shots.*.positive") ||
        style.summary().contains("demo_wash")) return fail(style.summary());
    for (auto line : {"width 1216", "scheduler normal", "shot_a · ipadapter_weight 0.45",
                      "shot_a, seed 202 · positive demo prompt a, second seed"})
      if (!style.settings.contains(line)) return fail(QString("no line ") + line);
    show_record(nullptr, read_run(root + "style_lab/complete/summary.json"));
    auto* dialog = run_dialog();
    auto* pane = dialog ? dialog->findChild<QPlainTextEdit*>("savedSettings") : nullptr;
    if (!pane || !pane->isReadOnly() || pane->toPlainText() != style.settings.join("\n"))
      return fail("the run view hides the other settings");
    delete dialog;
    const auto used = project(read_run(root + "style_lab/partial/run_meta.json"));
    if (!used.notes.join(" ").contains("config.json is missing")) return fail(used.summary());

    const auto lora = project(read_run(root + "lora_train/complete/meta.json")).settings;
    if (!lora.contains("lora.rank 16") || !lora.contains("alpha 16") || !lora.filter("config").isEmpty())
      return fail("training settings " + lora.join("; "));
    const auto study = read_run(root + "hpo/partial/study.json");
    const auto trial = project(with_trial(study, 1));
    if (bar(trial) != "unknown | unknown | euler | 25 | 5 | 11, 12") return fail("trial shows " + bar(trial));
    if (!trial.settings.contains("every shot · ipadapter_weight 0.4") || !trial.settings.contains("study seed 42"))
      return fail("trial settings " + trial.settings.join("; "));
  }

  // The higher of two saved layers wins whatever name it uses for the setting.
  const auto layered = project(QJsonObject{{"id", "demo"}, {"config", QJsonObject{{"checkpoint", "older"}, {"cfg", 4}}},
                                           {"resolved_config", QJsonObject{{"ckpt", "newer"}}}}, "workbench");
  if (layered.model != "newer" || layered.guidance != "4") return fail(layered.summary());
  // An older flat config: one adapter and its strength.
  const auto flat = project(QJsonObject{{"config", QJsonObject{{"lora", "demo"}, {"lora_strength", 0.7}}}}, "style_lab");
  if (flat.adapters != "demo × 0.7" || flat.model != none) return fail(flat.summary());
  const QJsonArray blocks{QJsonObject{{"type", "pag"}}, QJsonObject{{"type", "apg"}}};
  const auto guided = project(QJsonObject{{"config", QJsonObject{{"guidance", blocks}, {"cfg", 3.5}}}}, "style_lab");
  if (guided.guidance != "3.5" || !guided.settings.join("").contains("apg")) return fail(guided.summary());
  const auto launched = project(QJsonObject{{"id", "demo"}, {"overrides", QJsonArray{"trainer.max_steps=5"}}}, "workbench");
  if (!launched.settings.contains("launch override trainer.max_steps=5") ||
      !launched.notes.join(" ").contains("does not carry the run's saved settings")) return fail(launched.summary());

  QTemporaryDir folder;
  const auto write = [&](const char* name, const QByteArray& text) {
    QFile file(folder.filePath(name));
    return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
  };
  if (!write("resolved_config.yaml", "seed: 3\n") || !write("metrics.jsonl", "{\"step\": 1, \"loss\": NaN}\nnot json\n"))
    return fail("cannot write a synthetic run");
  const auto yaml = read_run(folder.filePath("metrics.jsonl"));
  const auto notes = project(yaml).notes.join(" ");
  if (!notes.contains("resolved_config.yaml") || !notes.contains("1 unreadable line")) return fail("notes " + notes);
  if (series(yaml.data)["loss"] != QJsonArray{QJsonArray{1, QJsonValue::Null}}) return fail("a NaN loss is not a gap");
  return true;
}

// The same rules for the documents a server reply carries.
bool replies_keep_their_format_and_status() {
  using namespace rp::dashboard::records;
  const QJsonObject benchmark{{"schema", "rp-benchmark-run@1"}, {"run_name", "demo"}};
  const QJsonObject bench{{"schema", "rp-paper-bench@1"}, {"suite", "demo"}, {"summary", QJsonArray{QJsonObject{}}}};
  if (project(benchmark).kind != "style_lab" || project(bench).kind != "paper_bench") return fail("schema");
  const auto training = [](const QString& name, const QJsonObject& meta) {
    return project(QJsonObject{{"name", name}, {"meta", meta}, {"curves", QJsonObject{}}});
  };
  const auto done = training("demo", {{"schema", "rp-train-run@1"}, {"kind", "lora"}, {"status", "finished"}});
  if (done.kind != "lora_train" || done.status != "complete") return fail(done.summary());
  // Neither says how the run ended, so neither may read complete, or partial, as if it were known.
  const auto silent = training("demo", {{"schema", "rp-train-run@1"}, {"kind", "lora"}});
  const auto study = training("demo", {{"schema", "rp-train-run@1"}, {"kind", "hpo"}});
  if (silent.status != "unknown" || study.status != "unknown" || study.kind != "hpo") return fail(study.summary());
  const auto workbench = training("wb-0123456789ab", {{"id", "0123456789ab"}, {"source", "workbench"}, {"kind", "hpo"},
                                                      {"status", "stopping"}, {"dry_run", true}});
  if (workbench.kind != "workbench" || workbench.status != "partial" || !workbench.summary().contains("Dry run"))
    return fail(workbench.summary());
  const auto broken = project(QJsonObject{{"id", "0123456789ab"}, {"status", "done"}, {"error", "disk full"}}, "workbench");
  return broken.status == "failed" || fail(broken.summary());
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");

  {
    using namespace rp::dashboard::records;
    QJsonObject data{{"name", "fixture"}, {"status", "running"},
                     {"config", QJsonObject{{"seed", 7}}},
                     {"resolved_config", QJsonObject{{"seed", 0}, {"steps", 10001}, {"base_model", "sdxl"}}}};
    for (auto kind : {"style_lab", "workbench", "lora_train", "hpo", "paper_bench"}) {
      auto r = project(data, kind);
      if (r.status != "partial" || r.seed != "0" || r.steps != "10001" || r.guidance != "unknown" ||
          r.summary() != project(data, kind).summary()) return 1;
    }
    if (!recorded_runs_agree_with_the_command_line() || !replies_keep_their_format_and_status() ||
        !views_show_the_saved_settings()) return 1;
    const QJsonArray rows{QJsonObject{{"step", 5010}}, QJsonObject{{"step", 5000}}, QJsonObject{{"step", 1}}};
    if (checkpoint(rows, 5003)["step"].toInt() != 5000 || !checkpoint(rows, 0).isEmpty()) return 1;
    QTableView table;
    Plot plot(&table);
    plot.resize(520, 200);
    QJsonArray points;
    for (int i = 0; i <= 10000; ++i)
      points.append(QJsonArray{i, i == 42 ? QJsonValue(QJsonValue::Null) : QJsonValue(i == 5003 ? 100 : 1)});
    plot.samples->reset(points);
    if (plot.samples->index(42,1).data().toString() != "Gap") return 1;
    table.selectRow(5002);
    QTest::keyClick(&plot, Qt::Key_Right);
    bool opened = false;
    plot.activate = [&] { opened = plot.index() == 5003; };
    QTest::keyClick(&plot, Qt::Key_Return);
    if (!opened || plot.samples->index(5003,1).data().toInt() != 100) return 1;
    for (int zoom : {1, 2, 4, 8}) {
      plot.zoom = zoom;
      auto image = plot.grab().toImage();
      int marks = 0;
      for (int y = 12; y <= 17; ++y)
        for (int x = 245; x < 275; ++x)
          if (image.pixelColor(x,y) != plot.palette().base().color()) ++marks;
      if (!marks) return 1;
    }
    QTemporaryDir directory;
    QFile file(directory.filePath("adapter.safetensors"));
    const QByteArray header = R"({"__metadata__":{"ss_network_dim":"16","ss_base_model_version":"flux"}})";
    quint64 size = qToLittleEndian<quint64>(header.size());
    if (!file.open(QIODevice::WriteOnly)) return 1;
    file.write(reinterpret_cast<const char*>(&size), 8);
    file.write(header);
    if (!file.resize(1LL << 30)) return 1; // Sparse, synthetic, no weights.
    file.close();
    if (!adapter_card(file, "sdxl").contains("mismatch") || file.pos() != header.size()+8) return 1;
  }
  rp::dashboard::ApiClient api(rp::dashboard::ApiTarget{
      rp::dashboard::validate_control_url("http://127.0.0.1:1").url, {}});
  TrainingWidget widget;
  widget.set_api_client(&api);
  widget.resize(1200, 800);
  widget.show();

  bool saw_error = false;
  QObject::connect(&widget, &TrainingWidget::error_occurred, [&saw_error] { saw_error = true; });
  widget.reload();
  for (int i = 0; i < 50; ++i) {
    QCoreApplication::processEvents(QEventLoop::AllEvents, 50);
    QTest::qWait(20);
  }
  if (!saw_error) {
    std::cerr << "FAIL: expected an error signal against a closed port\n";
    return 1;
  }
  if (!widget.plan().command.empty() || !widget.networks().empty()) {
    std::cerr << "FAIL: no data expected against a closed port\n";
    return 1;
  }

  // A failed GET names its path unchanged: "%2F" is not a placeholder for the status.
  QTcpServer server;
  if (!server.listen(QHostAddress::LocalHost, 0)) {
    std::cerr << "FAIL: no spare loopback port\n";
    return 1;
  }
  QObject::connect(&server, &QTcpServer::newConnection, &server, [&server] {
    while (QTcpSocket* socket = server.nextPendingConnection()) {
      QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket] {
        const QByteArray path = socket->readAll().split(' ').value(1);
        QByteArray body = path == "/training"
                                    ? QByteArray(R"({"dataset_dir":"/srv/lora/set one"})")
                                    : QByteArray(R"({"variants":[]})");
        if (path == "/research/bench/training") body = R"({"runs":[{"name":"demo"},{"name":"empty"}]})";
        if (path == "/research/bench/training/demo/norms")
          body = R"({"name":"demo","warning":"Diagnostic only","epochs":[{"file":"sample","epoch":2,
                    "layers":[{"name":"block","norm":2.5,"stable_rank":1.25}]}]})";
        if (path == "/research/bench/training/empty/norms") body = R"({"name":"empty","epochs":[]})";
        const QByteArray status = path.startsWith("/browse") ? "404 Not Found" : "200 OK";
        socket->write("HTTP/1.1 " + status + "\r\nContent-Type: application/json\r\nContent-Length: " +
                      QByteArray::number(body.size()) + "\r\nConnection: close\r\n\r\n" + body);
        socket->disconnectFromHost();
      });
    }
  });
  rp::dashboard::ApiClient local(rp::dashboard::ApiTarget{
      rp::dashboard::validate_control_url("http://127.0.0.1:" + std::to_string(server.serverPort()))
          .url,
      {}});
  TrainingWidget browsing;
  browsing.set_api_client(&local);
  QStringList errors;
  QObject::connect(&browsing, &TrainingWidget::error_occurred,
                   [&errors](const QString& message) { errors << message; });
  browsing.reload();
  const QString expected = QStringLiteral("GET ") +
                           QString::fromStdString(browse_url("/srv/lora/set one")) +
                           QStringLiteral(" failed (HTTP 404)");
  for (int i = 0; i < 150 && errors.filter(QStringLiteral("/browse")).isEmpty(); ++i)
    QTest::qWait(20);
  if (!errors.contains(expected)) {
    std::cerr << "FAIL: expected \"" << expected.toStdString() << "\", got \""
              << errors.join(QStringLiteral(" | ")).toStdString() << "\"\n";
    return 1;
  }

  auto* tree = browsing.findChild<QTreeWidget*>("epochNorms");
  auto* runs = browsing.findChild<QComboBox*>("normRuns");
  auto* compute = browsing.findChild<QPushButton*>("computeNorms");
  auto* tabs = browsing.findChild<QTabWidget*>();
  if (!tree || !runs || !compute || !tabs || compute->isEnabled()) return 1;
  tabs->setCurrentIndex(tabs->count() - 1);
  for (int i = 0; i < 80 && !compute->isEnabled(); ++i) QTest::qWait(20);
  if (runs->count() != 2 || runs->currentText() != "demo") return 1;
  compute->click();
  for (int i = 0; i < 80 && !compute->isEnabled(); ++i) QTest::qWait(20);
  auto* epoch = tree->topLevelItem(0);
  if (!epoch || !epoch->child(0) || epoch->child(0)->text(1) != "2.5" ||
      epoch->child(0)->text(2) != "1.25") return 1;
  compute->click();
  runs->setCurrentIndex(1);
  compute->click();
  for (int i = 0; i < 80 && !compute->isEnabled(); ++i) QTest::qWait(20);
  if (!compute->isEnabled() || tree->topLevelItemCount() != 0) return 1;

  std::cout << "training_gui_smoke_test OK (offscreen)\n";
  return 0;
}
