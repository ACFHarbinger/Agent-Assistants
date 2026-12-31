// Offscreen GUI smoke for the native dashboard Training screen (#229).
#include "screens/training/training_screen.hpp"

#include <QApplication>
#include <QFile>
#include <QFileInfo>
#include <QSlider>
#include <QTableWidget>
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
  if (saved.isUndefined()) return true;  // a run without a config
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
  auto text = saved.toVariant().toString();
  if (text.isEmpty()) text = name.section('/', -1) + (saved.isNull() ? " none" : " (empty)");
  return (record.summary() + "\n" + record.settings.join("\n")).contains(text) ||
         fail(record.id + " hides " + name + " " + text);
}

// One setting can be saved more than once, in configs that stand over each other. The bar shows
// what ran, and the settings list what it stands over.
bool the_value_that_ran_is_shown() {
  using namespace rp::dashboard::records;
  const auto parse = [](const char* text) { return QJsonDocument::fromJson(text).object(); };
  const auto shows = [&](const Record& r, const QString& adapters, const QString& seed, const QStringList& settings) {
    return (r.adapters == adapters && r.seed == seed && r.settings == settings) ||
           fail("shows " + r.adapters + " | " + r.seed + " | " + r.settings.join("; "));
  };
  const auto over = [&](const char* higher, const char* lower) {
    return project(QJsonObject{{"id", "demo"}, {"config", parse(lower)}, {"resolved_config", parse(higher)}}, "workbench");
  };
  // A study that tunes the strength alone: the adapter's name is only in the run's own config.
  auto study = reply_run(QJsonObject{{"config", parse(R"({"workflow_defaults":{"lora":"ink","lora_strength":0.8}})")}}, "hpo");
  study.docs["trials"] = QJsonArray{parse(R"({"params":{"workflow_defaults.lora_strength":0.6}})")};
  const QString other = "unknown";
  return shows(project(with_trial(study, 0)), "ink × 0.6", other, {"also saved: lora_strength 0.8"}) &&
         shows(over(R"({"lora_strength":0.6})", R"({"lora":"ink","lora_strength":0.8})"), "ink × 0.6", other,
               {"also saved: lora_strength 0.8"}) &&
         // Each pair has a strength of its own.
         shows(over(R"({"loras":[["ink",0.6]]})", R"({"lora_strength":0.8})"), "ink × 0.6", other, {"lora_strength 0.8"}) &&
         shows(over("{}", R"({"adapters":[],"loras":["ink"]})"), "ink", other, {"adapters none"}) &&
         shows(over("{}", R"({"loras":[],"lora_strength":0.8})"), "none", other, {"lora_strength 0.8"}) &&
         shows(over(R"({"seed":null})", R"({"seed":5})"), other, "none", {"also saved: seed 5"}) &&
         shows(over(R"({"seed":null})", R"({"seeds":[null,3]})"), other, "none, 3", {"seed none"}) &&
         shows(over("{}", R"({"shots":{"a":{"seed_overrides":null},"b":{"seed_overrides":[]}}})"), other, other,
               {"a · seed_overrides none", "b · seed_overrides none"}) &&
         shows(project(parse(R"({"trials":[],"seeds":[1],"shot_ids":["a","b"]})"), "hpo"), other, "1", {"shot_ids a, b"});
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
  const QJsonObject lower{{"checkpoint", "older"}, {"cfg", 4}, {"steps", 20}, {"width", 512}};
  const QJsonObject higher{{"ckpt", "newer"}, {"steps", 30}, {"width", 640}};
  const auto layered = project(QJsonObject{{"id", "demo"}, {"config", lower}, {"resolved_config", higher}}, "workbench");
  if (layered.model != "newer" || layered.guidance != "4" || layered.steps != "30") return fail(layered.summary());
  // The value it stands over was saved too, and is listed as such.
  if (layered.settings != QStringList{"width 640", "checkpoint older", "also saved: steps 20", "also saved: width 512"})
    return fail("layers " + layered.settings.join("; "));
  // An older flat config: one adapter and its strength.
  const auto flat = project(QJsonObject{{"config", QJsonObject{{"lora", "demo"}, {"lora_strength", 0.7}}}}, "style_lab");
  if (flat.adapters != "demo × 0.7" || flat.model != none) return fail(flat.summary());
  const QJsonArray blocks{QJsonObject{{"type", "pag"}}, QJsonObject{{"type", "apg"}}};
  const auto guided = project(QJsonObject{{"config", QJsonObject{{"guidance", blocks}, {"cfg", 3.5}}}}, "style_lab");
  if (guided.guidance != "3.5" || !guided.settings.join("").contains("apg")) return fail(guided.summary());
  const auto launched = project(QJsonObject{{"id", "demo"}, {"overrides", QJsonArray{"trainer.max_steps=5"}}}, "workbench");
  if (!launched.settings.contains("launch override trainer.max_steps=5") ||
      !launched.notes.join(" ").contains("does not carry the run's saved settings")) return fail(launched.summary());

  // Null switches a block off for one shot, and an empty prompt replaces the run's for one seed.
  const QJsonObject shot{{"guidance", QJsonValue::Null}, {"hires", QJsonValue::Null},
                         {"seed_overrides", QJsonObject{{"202", QJsonObject{{"negative", ""}}}}}};
  const QJsonObject off{{"workflow_defaults", QJsonObject{{"guidance", QJsonObject{{"type", "pag"}}}, {"clip_skip", ""},
                                                          {"cfg", QJsonValue::Null}, {"negative", "demo"}}},
                        {"shots", QJsonObject{{"shot_a", shot}, {"shot_b", QJsonValue::Null}}}};
  const auto switched = project(QJsonObject{{"config", off}}, "style_lab");
  if (!shows_every_value(switched, off)) return false;
  for (auto line : {"cfg none", "shot_a · guidance none", "shot_a · hires none", "shot_a, seed 202 · negative (empty)",
                    "shot_b none"})
    if (!switched.settings.contains(line)) return fail(QString("no line ") + line + " in " + switched.settings.join("; "));
  if (switched.guidance != "unknown") return fail(switched.summary());
  const auto plain = project(QJsonObject{{"config", QJsonObject{{"lora", ""}}}}, "style_lab");
  if (plain.adapters != "none" || !plain.settings.isEmpty()) return fail(plain.summary() + plain.settings.join("; "));
  // An override that is empty stands over the run's own value of the same name.
  const auto bare = project(QJsonObject{{"id", "demo"}, {"config", QJsonObject{{"lora", "demo"}, {"ckpt", "base"}}},
                                        {"resolved_config", QJsonObject{{"lora", ""}, {"ckpt", QJsonValue::Null}}}}, "workbench");
  if (bare.adapters != "none" || bare.model != "none" ||
      bare.settings != QStringList{"also saved: ckpt base", "also saved: lora demo"})
    return fail(bare.summary() + bare.settings.join("; "));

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

rp::dashboard::records::Plot* plot_of(QDialog* dialog) {
  for (auto* widget : dialog ? dialog->findChildren<QWidget*>() : QList<QWidget*>())
    if (auto* plot = dynamic_cast<rp::dashboard::records::Plot*>(widget)) return plot;
  return nullptr;
}

// What the server does to a curve of more than 2,000 points
// (control/src/dashboard/bench/training.py, curves()).
QJsonArray thin(const QJsonArray& points) {
  constexpr int buckets = 999;
  const int inner = points.size() - 2;
  const double stride = double(inner) / buckets;
  const auto value = [&](int i) { return points.at(i + 1).toArray().at(1).toDouble(); };
  QJsonArray kept{points.first()};
  for (int b = 0; b < buckets; ++b) {
    const int first = int(b * stride), end = b == buckets - 1 ? inner : int((b + 1) * stride);
    int low = first, high = first;
    for (int i = first; i < end; ++i) {
      if (value(i) < value(low)) low = i;
      if (value(i) > value(high)) high = i;
    }
    kept.append(points.at(std::min(low, high) + 1));
    if (low != high) kept.append(points.at(std::max(low, high) + 1));
  }
  kept.append(points.last());
  return kept;
}

// A run of 10,001 steps as the Training reply sends it, thinned, with steps 7,000 to 7,399 missing
// and a spike at 5,003. The curve is one line with one gap, and the spike stands, at every zoom.
bool thinned_curves_keep_their_gap_and_spike() {
  using namespace rp::dashboard::records;
  const QMap<QString, std::function<double(int)>> shapes{
      {"noisy", [](int i) { const double x = std::sin(i * 12.9898) * 43758.5453; return x - std::floor(x); }},
      {"falling", [](int i) { return 1 - i / 20000.; }},
      {"flat", [](int) { return 1.; }}};
  QJsonObject curves;
  int recorded = 0;
  for (auto shape = shapes.begin(); shape != shapes.end(); ++shape) {
    QJsonArray points;
    for (int i = 0; i <= 10000; ++i)
      if (i < 7000 || i >= 7400) points.append(QJsonArray{i, i == 5003 ? 100. : shape.value()(i)});
    recorded = points.size();
    curves[shape.key()] = thin(points);
    if (curves[shape.key()].toArray().size() > 2000) return fail("the fixture is not thinned");
  }
  show_record(nullptr, reply_run({{"name", "demo"}, {"meta", QJsonObject{{"schema", "rp-train-run@1"}}},
                                  {"steps", recorded}, {"curves", curves}}));
  auto* dialog = run_dialog();
  auto* plot = plot_of(dialog);
  if (!plot) return fail("no curve");
  plot->setFixedSize(5000, 200);
  QCoreApplication::processEvents();
  const auto& steps = plot->samples->steps;
  const auto box = plot->area();
  for (auto* metric : dialog->findChildren<QComboBox*>()) {
    if (metric->accessibleName() != "Metric") continue;
    for (int shape = 0; shape < metric->count(); ++shape) {
      metric->setCurrentIndex(shape);
      const int spike = steps.indexOf(5003);
      const int gap = std::lower_bound(steps.begin(), steps.end(), 7400) - steps.begin();
      if (spike < 0 || plot->samples->index(spike, 1).data().toInt() != 100) return fail("the table lost the spike");
      for (int zoom : {1, 2, 4, 8}) {
        const auto where = QString("%1 at %2×: ").arg(metric->currentText()).arg(zoom);
        plot->zoom = zoom;
        const auto ink = [&](const QImage& image, int x, int top, int bottom) {
          for (int y = top; y <= bottom; ++y)
            if (image.pixelColor(x, y) != plot->palette().base().color()) return true;
          return false;
        };
        const auto at = [&](int i) {
          const auto [first, end] = plot->range();
          return box.left() + box.width() * (steps[i] - steps[first]) / (steps[end - 1] - steps[first]);
        };
        plot->table->selectRow(gap + 20);  // on the line, clear of the gap
        const auto image = plot->grab().toImage();
        QList<std::pair<int, int>> blanks;  // the columns without a line
        for (int x = int(box.left()) + 2; x < int(box.right()) - 2; ++x) {
          if (ink(image, x, int(box.top()), int(box.bottom()))) continue;
          if (blanks.isEmpty() || blanks.last().second != x - 1) blanks << std::pair{x, x};
          else blanks.last().second = x;
        }
        if (blanks.size() != 1) return fail(where + QString("%1 gaps drawn").arg(blanks.size()));
        if (std::abs(blanks[0].first - at(gap - 1)) > 4 || std::abs(blanks[0].second - at(gap)) > 4)
          return fail(where + "the gap is drawn in the wrong place");
        plot->table->selectRow(spike - 5);  // beside the spike, so the cursor does not mark it
        const auto beside = plot->grab().toImage();
        if (!ink(beside, qRound(at(spike)), int(box.top()) - 1, int(box.top()) + 2)) return fail(where + "no spike");
      }
    }
  }
  delete dialog;

  // A curve that was not thinned still shows a single missing step, also in a view of two points.
  QTableView table;
  Plot whole(&table);
  whole.resize(520, 200);
  whole.samples->reset({QJsonArray{0, 1}, QJsonArray{1, 1}, QJsonArray{2, 1}, QJsonArray{4, 1}, QJsonArray{5, 1}});
  table.selectRow(0);
  const auto image = whole.grab().toImage();
  const auto line = [&](double step) {
    return image.pixelColor(int(whole.area().left() + whole.area().width() * step / 5), 100) != whole.palette().base().color();
  };
  if (!line(1.5) || line(3) || !line(4.5)) return fail("a missing step is not a gap");
  table.selectRow(3);
  whole.zoom = 4;
  const auto close = whole.grab().toImage();
  return close.pixelColor(260, 100) == whole.palette().base().color() || fail("zooming in closed a gap");
}

// Enter on a point says what is known of the checkpoints, and no more.
bool checkpoints_are_reported_as_recorded() {
  using namespace rp::dashboard::records;
  const auto said = [](const QJsonValue& checkpoints) {
    QJsonObject row{{"name", "demo"}, {"steps", 3}, {"curves", QJsonObject{{"loss", QJsonArray{QJsonArray{0, 1},
                    QJsonArray{10, 1}, QJsonArray{20, 1}}}}}};
    if (!checkpoints.isUndefined()) row["checkpoints"] = checkpoints;
    show_record(nullptr, reply_run(row, "lora_train"));
    auto* dialog = run_dialog();
    auto* plot = plot_of(dialog);
    plot->table->selectRow(1);
    QTest::keyClick(plot, Qt::Key_Return);
    const auto* message = dialog->findChild<QLabel*>("curveMessage");
    const auto text = message ? message->text() : QString("no message");
    delete dialog;
    return text;
  };
  const QJsonObject later{{"path", "demo-20"}, {"step", 20}}, unplaced{{"path", "demo-last"}};
  const QMap<QString, QJsonValue> expected{
      {"carries no checkpoint list", QJsonValue::Undefined},
      {"lists no checkpoints", QJsonArray{}},
      {"No checkpoint is recorded at or before step 10. 1 has no recorded step.", QJsonArray{later, unplaced}},
      {"Checkpoint at step 10 · demo-10. It lists no samples.",
       QJsonArray{QJsonObject{{"path", "demo-10"}, {"step", 10}}, later}}};
  for (auto it = expected.begin(); it != expected.end(); ++it)
    if (const auto text = said(it.value()); !text.contains(it.key())) return fail("\"" + text + "\" is not \"" + it.key() + "\"");
  return true;
}

// Folders the recorded runs do not cover. The status is what the projector gives the same files.
bool odd_folders_read_as_the_projector_reads_them() {
  using namespace rp::dashboard::records;
  using Files = QMap<QString, QByteArray>;
  const auto reads = [&](const Files& files, const QString& kind, const QString& status, const QString& says = {}) {
    QTemporaryDir folder;
    for (auto it = files.begin(); it != files.end(); ++it) {
      QFile file(folder.filePath(it.key()));
      if (!file.open(QIODevice::WriteOnly) || file.write(it.value()) != it.value().size()) return fail("cannot write");
    }
    const auto record = project(read_run(folder.filePath(files.firstKey())));
    return (record.kind == kind && record.status == status && record.summary().contains(says)) ||
           fail(files.keys().join(" + ") + " reads " + record.summary());
  };
  return reads({{"config.json", "{}"}, {"summary.json", "{}"}, {"score_dev_t1.json", R"({"composite_score":[0.1,0.2]})"}},
               "style_lab", "partial") &&
         reads({{"config.json", "{}"}, {"summary.json", R"({"dev":{"composite_score":[0.1,0.2]}})"}}, "style_lab", "complete") &&
         reads({{"summary.json", "{broken"}}, "style_lab", "partial", "summary.json is not a readable") &&
         reads({{"train_summary.json", "{broken"}}, "lora_train", "unknown") &&
         reads({{"trainer_state.json", R"({"global_step":5})"}}, "lora_train", "partial") &&
         reads({{"adapter_config.json", R"({"r":4})"}, {"resolved_config.yaml", "seed: 3\n"}}, "lora_train", "partial",
               "resolved_config.yaml also holds settings") &&
         // A document that holds a list or null can be read, but says nothing of the run.
         reads({{"summary.json", "[]"}}, "style_lab", "unknown") && reads({{"summary.json", "null"}}, "style_lab", "unknown") &&
         reads({{"run.json", "[]"}}, "workbench", "unknown") && reads({{"run.json", "{broken"}}, "workbench", "partial") &&
         reads({{"run.json", "[]"}, {"score_dev_t1.json", R"({"composite_score":1})"}}, "workbench", "partial") &&
         reads({{"meta.json", "[]"}, {"train_summary.json", "{broken"}}, "lora_train", "unknown") &&
         reads({{"meta.json", "{}"}, {"study.json", "[]"}}, "hpo", "partial") &&
         reads({{"config.json", "\xEF\xBB\xBF{}"}}, "style_lab", "unknown", "config.json is not a readable") &&
         reads({{"records.jsonl", "{}"}, {"run.json", "{}"}}, "paper_bench", "partial") &&
         reads({{"monkey.safetensors", "x"}}, "lora_train", "unknown") &&
         reads({{"study.json", R"({"budget":2,"trials":[null,null]})"}}, "hpo", "complete");
}

// A study launched from the Workbench has run.json and study.json in one folder.
bool workbench_studies_keep_their_trials() {
  using namespace rp::dashboard::records;
  QTemporaryDir folder;
  const auto write = [&](const char* name, const QByteArray& text) {
    QFile file(folder.filePath(name));
    return file.open(QIODevice::WriteOnly) && file.write(text) == text.size();
  };
  if (!write("run.json", R"({"id":"0123456789ab","status":"running"})") ||
      !write("study.json", R"({"schema":"rp-hpo-study@1","status":"finished","budget":4,"seeds":[11,12],"trials":[
        {"index":0,"status":"ok","params":{"steps":20}},{"index":1,"status":"ok","params":{"steps":25}}]})"))
    return fail("cannot write a synthetic study");
  for (auto name : {"run.json", "study.json"}) {
    const auto run = read_run(folder.filePath(name));
    const auto record = project(run);
    if (record.kind != "workbench" || record.status != "partial" || record.state != "running" || record.seed != "11, 12")
      return fail(record.summary());
    if (run.docs["trials"].toArray().size() != 2) return fail(QString(name) + " offers no trials");
    const auto trial = project(with_trial(run, 1));
    if (trial.steps != "25" || trial.status != "partial" || trial.state != "this trial: ok") return fail(trial.summary());
  }
  // A run that did not say how it ended is not finished because its study is.
  if (!write("run.json", R"({"id":"0123456789ab"})")) return fail("cannot write a synthetic run");
  const auto silent = project(read_run(folder.filePath("run.json")));
  if (silent.status != "partial" || !silent.state.isEmpty()) return fail(silent.summary());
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
  const bool missing_host_fixtures =
      rp::dashboard::test::host_file("host/test/fixtures/run_records/expected.json").empty();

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
        !views_show_the_saved_settings() || !the_value_that_ran_is_shown() || !odd_folders_read_as_the_projector_reads_them() ||
        !workbench_studies_keep_their_trials() || !thinned_curves_keep_their_gap_and_spike() ||
        !checkpoints_are_reported_as_recorded()) return 1;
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
  QStringList asked;
  bool fail_norm_runs = false;
  bool non_array_norm_runs = false;
  QObject::connect(&server, &QTcpServer::newConnection, &server, [&server, &asked, &fail_norm_runs, &non_array_norm_runs] {
    while (QTcpSocket* socket = server.nextPendingConnection()) {
      QObject::connect(socket, &QTcpSocket::readyRead, socket, [socket, &asked, &fail_norm_runs, &non_array_norm_runs] {
        const QByteArray path = socket->readAll().split(' ').value(1);
        asked << path;
        QByteArray body = path == "/training"
                                    ? QByteArray(R"({"dataset_dir":"/srv/lora/set one"})")
                                    : QByteArray(R"({"variants":[]})");
        if (path == "/research/bench/training") {
          if (fail_norm_runs) {
            body = QByteArray(R"({"error":"unavailable"})");
          } else {
            body = non_array_norm_runs
                       ? QByteArray(R"({"runs":"nope"})")
                       : QByteArray(R"({"runs":[{"name":"demo"},{"name":"empty"},{"name":"wb-0123456789ab"},{"name":"wb-ba9876543210"}]})");
          }
        }
        if (path == "/research/bench/training/demo")
          body = R"({"name":"demo","meta":{},"steps":2,"curves":{"loss":[[0,1],[10,0.5]]}})";
        if (path == "/research/bench/training/wb-0123456789ab")
          body = R"({"name":"wb-0123456789ab","meta":{"id":"0123456789ab","source":"workbench","status":"done"},
                    "steps":2,"curves":{"loss":[[0,1],[10,0.5]]}})";
        if (path == "/research/bench/training/wb-ba9876543210")
          body = R"({"name":"wb-ba9876543210","meta":{},"steps":2,"curves":{"loss":[[0,1],[10,0.5]]}})";
        if (path == "/workbench/runs/0123456789ab/checkpoints")
          body = R"({"id":"0123456789ab","checkpoints":[{"seq":1,"path":"demo-10.safetensors","step":10}],"next_seq":1})";
        if (path == "/research/bench/training/demo/norms")
          body = R"({"name":"demo","warning":"Diagnostic only","epochs":[{"file":"sample","epoch":2,
                    "layers":[{"name":"block","norm":2.5,"stable_rank":1.25}]}]})";
        if (path == "/research/bench/training/empty/norms") body = R"({"name":"empty","epochs":[]})";
        const QByteArray status = path.startsWith("/browse") ? "404 Not Found"
                                  : (path == "/research/bench/training" && fail_norm_runs)
                                        ? "500 Internal Server Error"
                                        : "200 OK";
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
  if (runs->count() != 4 || runs->currentText() != "demo") return 1;

  // The Training reply has no checkpoints. A Workbench run's come from the launcher, any other's do not.
  auto* curves = browsing.findChild<QPushButton*>("trainingCurves");
  const auto opened = [&](int run) {
    runs->setCurrentIndex(run);
    curves->click();
    for (int i = 0; i < 80 && !run_dialog(); ++i) QTest::qWait(20);
    auto* dialog = run_dialog();
    auto* plot = plot_of(dialog);
    if (!plot) return QString("no run view");
    QTest::keyClick(plot, Qt::Key_End);
    QTest::keyClick(plot, Qt::Key_Return);
    QString text = dialog->windowTitle();
    for (const auto* label : dialog->findChildren<QLabel*>()) text += "\n" + label->text();
    delete dialog;
    return text;
  };
  if (const auto text = opened(0); !text.contains("carries no checkpoint list")) return fail(text), 1;
  if (!asked.filter("/checkpoints").isEmpty()) return fail("asked the launcher about another run"), 1;
  if (const auto text = opened(2); !text.contains("wb-0123456789ab") || !text.contains("demo-10.safetensors"))
    return fail(text), 1;
  if (asked.filter("/checkpoints") != QStringList{"/workbench/runs/0123456789ab/checkpoints"} || run_dialog())
    return fail("asked for the checkpoints " + asked.filter("/checkpoints").join(" ")), 1;
  // The fake launcher sends no list for this one, which is not the same as a run without checkpoints.
  if (const auto text = opened(3); !text.contains("checkpoint list could not be read") ||
      !text.contains("carries no checkpoint list")) return fail(text), 1;
  runs->setCurrentIndex(0);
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

  // A failed or non-array /research/bench/training reply keeps the last good run list.
  runs->setCurrentIndex(0);
  compute->click();
  for (int i = 0; i < 80 && !compute->isEnabled(); ++i) QTest::qWait(20);
  if (runs->count() != 4 || tree->topLevelItemCount() == 0) return fail("need a last good norms view"), 1;
  QPushButton* refresh_runs = nullptr;
  for (auto* btn : browsing.findChildren<QPushButton*>())
    if (btn->text() == QStringLiteral("Refresh runs")) refresh_runs = btn;
  if (!refresh_runs) return fail("missing Refresh runs button"), 1;
  const auto norms_status_has = [&](const QString& text) {
    for (auto* label : browsing.findChildren<QLabel*>())
      if (label->text().contains(text)) return true;
    return false;
  };
  const auto wait_norm_refresh = [&]() {
    refresh_runs->click();
    for (int i = 0; i < 80 && !norms_status_has(QStringLiteral("Loading training runs")); ++i)
      QTest::qWait(20);
    for (int i = 0; i < 80 && norms_status_has(QStringLiteral("Loading training runs")); ++i)
      QTest::qWait(20);
  };
  fail_norm_runs = true;
  wait_norm_refresh();
  if (runs->count() != 4 || tree->topLevelItemCount() == 0)
    return fail("failed /research/bench/training reply cleared the last good norms list"), 1;
  if (!norms_status_has(QStringLiteral("Training runs unavailable")))
    return fail("failed norms list reply did not show the status error"), 1;
  fail_norm_runs = false;
  non_array_norm_runs = true;
  wait_norm_refresh();
  if (runs->count() != 4 || tree->topLevelItemCount() == 0)
    return fail("non-array /research/bench/training reply cleared the last good norms list"), 1;
  if (!norms_status_has(QStringLiteral("Training runs unavailable")))
    return fail("non-array norms list reply did not show the status error"), 1;
  non_array_norm_runs = false;
  wait_norm_refresh();
  for (int i = 0; i < 80 && !compute->isEnabled(); ++i) QTest::qWait(20);
  if (runs->count() != 4 || !compute->isEnabled())
    return fail("a later /research/bench/training success did not replace the kept list"), 1;

  const QString fixture_path =
      QFileInfo(QString::fromUtf8(__FILE__)).dir().filePath("checkpoint_compare_fixture.json");
  QFile fixture_file(fixture_path);
  if (!fixture_file.open(QIODevice::ReadOnly)) return fail("cannot read compare fixture"), 1;
  TrainingWidget compare;
  compare.set_api_client(&api);
  compare.resize(1200, 800);
  compare.show();
  if (!compare.load_compare_json(fixture_file.readAll().toStdString()))
    return fail("compare fixture did not load"), 1;
  auto* grid = compare.findChild<QTableWidget*>("sampleGrid");
  auto* slider = compare.findChild<QSlider*>("stepSlider");
  auto* sweep = compare.findChild<QTableWidget*>("sweepGrid");
  if (!grid || !slider || !sweep) return fail("compare widgets missing"), 1;
  if (compare.compare_grid().matched != 17 || compare.compare_grid().unmatched != 1)
    return fail("fixture pairs did not line up"), 1;
  int empty_cells = 0;
  int filled_gaps = 0;
  for (int row = 0; row < grid->rowCount(); ++row) {
    const QString left = grid->item(row, 3) ? grid->item(row, 3)->text() : QString();
    const QString right = grid->item(row, 4) ? grid->item(row, 4)->text() : QString();
    if (right == QLatin1String("empty")) {
      ++empty_cells;
      if (!left.isEmpty() && right == left) ++filled_gaps;
    }
  }
  if (empty_cells != 1 || filled_gaps != 0)
    return fail("unmatched cell was not shown empty"), 1;
  const auto steps = compare.compare_steps();
  int shared_index = -1;
  int missing_index = -1;
  for (int i = 0; i < static_cast<int>(steps.size()); ++i) {
    if (steps[static_cast<size_t>(i)] == 300) shared_index = i;
    if (steps[static_cast<size_t>(i)] == 700) missing_index = i;
  }
  if (shared_index < 0 || missing_index < 0) return fail("fixture slider steps missing"), 1;
  compare.set_compare_step_index(shared_index);
  if (compare.compare_step() != 300) return fail("slider did not move to step 300"), 1;
  if (!compare.compare_slider_status().contains("step 300") ||
      compare.compare_slider_status().contains("has no sample"))
    return fail(compare.compare_slider_status()), 1;
  compare.set_compare_step_index(missing_index);
  if (compare.compare_step() != 700) return fail("slider did not move to step 700"), 1;
  if (!compare.compare_slider_status().contains("has no sample at step 700"))
    return fail(compare.compare_slider_status()), 1;
  if (sweep->rowCount() == 0 || sweep->columnCount() != 4)
    return fail("sweep grid was not shown side by side"), 1;

  auto* samples = compare.findChild<QTableWidget*>("sliderSamples");
  auto* diff = compare.findChild<QLabel*>("sliderDiff");
  if (!samples || !diff || !compare.load_compare_json(R"({"runs":[
      {"id":"left","samples":[
        {"epoch":2,"step":20,"prompt":"a","seed":1,"path":"extra.png"},
        {"epoch":2,"step":20,"prompt":"a","seed":1,"path":"same.png"},
        {"epoch":2,"step":30,"prompt":"a","seed":1,"path":"later.png"}]},
      {"id":"right","samples":[
        {"epoch":2,"step":20,"prompt":"a","seed":1,"path":"same.png"},
        {"epoch":2,"step":30,"prompt":"a","seed":1,"path":"later.png"},
        {"epoch":2,"step":30,"prompt":"a","seed":1,"path":"later.png"}]}
    ]})")) return fail("duplicate slider fixture did not load"), 1;
  compare.set_compare_step_index(0);
  if (samples->rowCount() != 2 || samples->item(0, 1)->text() != "extra.png" ||
      samples->item(0, 2)->text() != "empty" || samples->item(1, 1)->text() != "same.png" ||
      samples->item(1, 2)->text() != "same.png" || !diff->text().contains("1 missing"))
    return fail("slider lost the extra path or paired it with the wrong cell"), 1;
  compare.set_compare_step_index(1);
  if (samples->rowCount() != 2 || samples->item(0, 1)->text() != "later.png" ||
      samples->item(0, 2)->text() != "later.png" || samples->item(1, 1)->text() != "empty" ||
      samples->item(1, 2)->text() != "later.png" || !diff->text().contains("1 extra"))
    return fail("slider hid a repeated path or borrowed another step"), 1;
  compare.set_compare_base_run("right");
  if (samples->rowCount() != 2 || samples->item(1, 1)->text() != "empty" ||
      !diff->text().contains("1 missing"))
    return fail("changing the base should reverse the difference and preserve the gap"), 1;

  if (missing_host_fixtures) {
    std::cout << "SKIPPED: the host's recorded runs (host/test/fixtures/run_records) are not here\n";
    return 77;
  }
  std::cout << "training_gui_smoke_test OK (offscreen)\n";
  return 0;
}
