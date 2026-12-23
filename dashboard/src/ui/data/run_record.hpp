#pragma once

// Read-only projection. Nothing in this layer writes run state or starts jobs.
//
// Formats and statuses follow the command line's projector, host/src/research/runs/projector.py in
// the Rogue Play repository. host/test/fixtures/run_records there holds both to the same answers.
#include <QCryptographicHash>
#include <QDir>
#include <QDirIterator>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QRegularExpression>
#include <QtEndian>
#include <algorithm>

namespace rp::dashboard::records {

inline QString field(const QJsonObject& object, std::initializer_list<const char*> names) {
  for (auto key : names) {
    auto value = object[key];
    if (value.isArray()) return QString::fromUtf8(QJsonDocument(value.toArray()).toJson(QJsonDocument::Compact));
    if (value.isObject()) return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
    const auto text = value.toVariant().toString().trimmed();
    if (!text.isEmpty()) return text;
  }
  return "unknown";
}

// ---- what the app holds of a run ---------------------------------------------

struct Run {
  QString kind;       // the projector's name for the format; empty when no format matches
  QString name;       // the folder, or the id in a reply
  QJsonObject docs;   // the saved documents the run is judged by, and flags for its other files
  QJsonObject data;   // curves, metrics and checkpoints for the chart
  QStringList notes;  // what a reader should know about how this was read
};

inline QString format_label(const QString& kind) {
  return QMap<QString, QString>{{"style_lab", "Style lab"}, {"workbench", "Workbench"}, {"hpo", "Tuning"},
                                {"lora_train", "Training"}, {"paper_bench", "Paper bench"}}
      .value(kind, "Unknown format");
}

// complete, failed or partial for a recorded word; empty for a word the projector does not know.
inline QString status_word(const QJsonValue& recorded) {
  const auto word = recorded.toString().trimmed().toLower();
  if (QStringList{"done", "finished", "completed", "complete", "ok", "succeeded"}.contains(word)) return "complete";
  if (QStringList{"failed", "error", "crashed", "stopped_non_finite"}.contains(word)) return "failed";
  if (QStringList{"running", "queued", "pending", "in_progress", "started", "partial", "cancelled", "canceled",
                  "interrupted"}.contains(word)) return "partial";
  return {};
}

inline bool scored(const QJsonObject& scores) {
  for (auto name : {"composite_score", "dino_style_cos", "dino_cos", "siglip_cos", "dino_style_mmd2", "dino_mmd2",
                    "siglip_mmd2", "cel_low_zdist"}) {
    const auto value = scores[name];
    const auto pair = value.toArray();
    if (value.isDouble() || (pair.size() == 2 && pair.at(1).isDouble())) return true;
  }
  return false;
}

// The status of the whole run. A trial is judged by its study, so a finished trial of a
// half-finished study stays partial. A reply without the closing documents reads unknown.
inline QString judge(const Run& run) {
  const auto has = [&](const char* name) { return run.docs.contains(QLatin1String(name)); };
  const auto doc = [&](const char* name) { return run.docs[QLatin1String(name)].toObject(); };
  const auto recorded = [&](std::initializer_list<const char*> names) {
    QString status;
    for (auto name : names) {
      if (!doc(name)["error"].toString().trimmed().isEmpty()) return QString("failed");
      if (status.isEmpty()) status = status_word(doc(name)["status"]);
    }
    return status;
  };
  const QString unfinished = has("evidence") ? "partial" : "unknown";
  if (run.kind == "style_lab") {
    const auto status = recorded({"summary", "run_meta"});
    if (!status.isEmpty()) return status;
    const auto summary = doc("summary");
    const bool measured = has("scores") || scored(summary["dev"].toObject()) || scored(summary["eval"].toObject()) ||
                          doc("significance")["sig"].isString();
    return (has("summary") && measured) || (has("run_meta") && has("scores")) ? "complete" : unfinished;
  }
  if (run.kind == "workbench") {
    const auto status = recorded({"run"});
    return !status.isEmpty() ? status : has("summary") ? "complete" : unfinished;
  }
  if (run.kind == "hpo" && has("study")) {
    const auto study = doc("study");
    const auto status = status_word(study["status"]);
    if (!status.isEmpty()) return status;
    const auto trials = study["trials"].toArray();
    int failed = 0;
    for (const QJsonValue trial : trials) failed += trial["status"].toString() != "ok";
    const int count = study["n_trials"].toInt(trials.size());
    const int budget = study["budget"].toInt();
    if (!count || count < budget) return "partial";
    if (study["n_failed"].toInt(failed) == count) return "failed";
    return budget > 0 || study["best"].isObject() ? "complete" : "partial";
  }
  if (run.kind == "hpo" && has("hpo")) {
    if (doc("hpo")["trials"].toArray().isEmpty()) return "partial";
    return doc("hpo")["best"].isObject() ? "complete" : "failed";
  }
  if (run.kind == "lora_train") {
    const auto status = recorded({"meta", "summary"});
    if (!status.isEmpty()) return status;
    return doc("meta")["summary"].isObject() || has("summary") || has("eval") || has("final_weights") ? "complete"
                                                                                                    : unfinished;
  }
  if (run.kind == "paper_bench" && has("result")) {
    const auto protocol = doc("result")["protocol"].toObject();
    const int runs = protocol["runs"].toInt();
    if (runs > 0 && protocol["failed_runs"].toInt() >= runs) return "failed";
    return doc("result")["summary"].toArray().isEmpty() ? "partial" : "complete";
  }
  return unfinished;
}

// ---- reading a run -----------------------------------------------------------

// The run in a server reply, or in one document of a known format.
inline Run reply_run(const QJsonObject& row, QString kind = {}) {
  const auto meta = row["meta"].isObject() ? row["meta"].toObject() : row;
  const auto schema = meta["schema"].toString();
  const auto name = field(row, {"id", "run_id", "run_name", "name"});
  if (kind.isEmpty()) {
    if (name.startsWith("wb-") || meta["source"].toString() == "workbench") kind = "workbench";
    else if (schema == "rp-paper-bench@1") kind = "paper_bench";
    else if (schema == "rp-benchmark-run@1") kind = "style_lab";
    else if (schema == "rp-hpo-study@1" || row.contains("trials") || meta["kind"].toString() == "hpo") kind = "hpo";
    else if (schema == "rp-train-run@1" || meta["kind"].toString() == "lora" || row["curves"].isObject())
      kind = "lora_train";
    else if (row.contains("id")) kind = "workbench";
  }
  Run run{kind, name, {}, row, {}};
  if (kind == "workbench") {
    // A Training reply for a Workbench run may carry the trainer's record in place of run.json.
    const bool launcher = !row.contains("meta") || meta["source"].toString() == "workbench";
    run.docs[launcher ? "run" : "meta"] = meta;
    if (launcher) run.docs["evidence"] = true;
  } else if (kind == "hpo") {
    run.docs[row.contains("meta") ? "meta" : "study"] = meta;
  } else if (kind == "lora_train") {
    run.docs["meta"] = meta;
  } else if (kind == "paper_bench") {
    run.docs["result"] = meta;
  } else if (kind == "style_lab") {
    run.docs[schema == "rp-benchmark-run@1" ? "run_meta" : "summary"] = meta;
  }
  for (auto extra : {"config", "resolved_config"})
    if (row[extra].isObject()) run.docs[extra] = row[extra];
  return run;
}

inline constexpr qint64 max_document = 32 * 1024 * 1024;

// Python writes NaN and Infinity, which are not JSON. They are read as null, a gap in a curve.
inline QJsonDocument parse_document(QByteArray text) {
  auto parsed = QJsonDocument::fromJson(text);
  if (parsed.isNull() && (text.contains("NaN") || text.contains("Infinity"))) {
    static const QRegularExpression bare(R"((?<=[:\[,\s])(NaN|-?Infinity)(?=\s*[,\]}]))");
    parsed = QJsonDocument::fromJson(QString::fromUtf8(text).replace(bare, "null").toUtf8());
  }
  return parsed;
}

// The run in the folder of the picked file, recognised the way the projector does. Like the
// projector, this follows no symlink and opens no file with "key" in its name.
inline Run read_run(const QString& path) {
  const QDir dir(QFileInfo(path).canonicalPath());
  const auto files = dir.entryList(QDir::Files | QDir::NoSymLinks, QDir::Name);
  const auto exists = [&](const QString& name) { return files.contains(name) && !name.contains("key", Qt::CaseInsensitive); };
  Run run{{}, dir.dirName(), {}, {}, {}};
  if (QFileInfo(path).isSymLink()) return run;
  const auto open = [&](QFile& file) {
    if (file.size() <= max_document && file.open(QIODevice::ReadOnly)) return true;
    run.notes << QFileInfo(file).fileName() + " is unreadable or larger than 32 MiB, so it was left out.";
    return false;
  };
  const auto read = [&](const QString& name) -> QJsonValue {
    QFile file(dir.filePath(name));
    if (!exists(name) || !open(file)) return QJsonValue::Undefined;
    const auto parsed = parse_document(file.readAll());
    if (parsed.isObject()) return parsed.object();
    run.notes << name + " is not a readable JSON object, so it was left out.";
    return QJsonValue::Undefined;
  };
  const auto read_lines = [&](const QString& name) {
    QJsonArray rows;
    QFile file(dir.filePath(name));
    if (!exists(name) || !open(file)) return rows;
    int bad = 0;
    while (!file.atEnd()) {
      const auto line = file.readLine().trimmed();
      if (line.isEmpty()) continue;
      const auto parsed = parse_document(line);
      if (parsed.isObject()) rows.append(parsed.object());
      else ++bad;
    }
    if (bad) run.notes << QString("%1 has %2 unreadable lines, which were left out.").arg(name).arg(bad);
    return rows;
  };
  const auto keep = [&](const char* name, const QJsonValue& value) {
    if (value.isObject()) run.docs[QLatin1String(name)] = value;
    return value.isObject();
  };
  const auto any = [&](std::initializer_list<const char*> names) {
    return std::any_of(names.begin(), names.end(), [&](auto name) { return exists(name); });
  };
  QStringList scores, weights;
  static const QRegularExpression score("^score_[a-z0-9]+_[a-z0-9]+\\.json$");
  for (const auto& name : files) {
    if (!exists(name)) continue;
    if (score.match(name).hasMatch()) scores << name;
    if (name.endsWith(".safetensors", Qt::CaseInsensitive)) weights << name;
  }

  const auto picked = QFileInfo(path).fileName();
  const auto result = [&](const QString& name) -> QJsonValue {
    if (!name.endsWith(".json", Qt::CaseInsensitive)) return QJsonValue::Undefined;
    const auto notes = run.notes;
    const auto doc = read(name);
    run.notes = notes;  // Other files of the folder are only looked at, not missed.
    return doc["schema"].toString() == "rp-paper-bench@1" ? doc : QJsonValue::Undefined;
  };
  const auto run_doc = read("run.json").toObject(), meta = read("meta.json").toObject();
  const bool records = std::any_of(files.begin(), files.end(), [&](const QString& name) {
    return name.endsWith(".jsonl") && name != "metrics.jsonl" && exists(name);
  });
  if (exists("run.json")) {
    const bool raw = !run_doc.isEmpty() && run_doc["id"].toString().trimmed().isEmpty() && records;
    run.kind = raw ? "paper_bench" : "workbench";
  } else if (any({"study.json", "hpo.json", "trials.jsonl"}) || meta["kind"].toString() == "hpo") {
    run.kind = "hpo";
  } else if (meta["schema"].toString() == "rp-train-run@1" || meta["kind"].toString() == "lora" || !weights.isEmpty() ||
             any({"dataset_config.toml", "resolved_config.yaml", "adapter_config.json", "trainer_state.json",
                  "train_summary.json"})) {
    run.kind = "lora_train";
  } else if (exists("records.jsonl")) {
    run.kind = "paper_bench";
  } else if (!scores.isEmpty() || any({"run_meta.json", "summary.json", "config.json", "config_used.json",
                                       "baseline_config.json", "change.txt"})) {
    run.kind = "style_lab";
  }
  // A paper-bench result is a run of its own wherever it is saved.
  if (run.kind != "paper_bench" && keep("result", result(picked))) run.kind = "paper_bench";

  const auto config = [&](std::initializer_list<const char*> names) {
    for (auto name : names)
      if (keep("config", read(name))) return true;
    return false;
  };
  const auto show = [&](const char* name) { run.data = run.docs.value(QLatin1String(name)).toObject(); };
  if (run.kind == "style_lab") {
    keep("summary", read("summary.json"));
    keep("significance", read("significance.json"));
    const auto benchmark = read("run_meta.json");
    if (benchmark["schema"].toString() == "rp-benchmark-run@1") keep("run_meta", benchmark);
    for (const auto& name : scores)
      if (scored(read(name).toObject())) run.docs["scores"] = true;
    const bool configured = config({"config.json", "config_used.json", "baseline_config.json"});
    if (configured || run.docs.contains("scores") || run.docs.contains("run_meta") || any({"change.txt", "run.log"}) ||
        dir.exists("images") || dir.exists("t1") || dir.exists("graphs"))
      run.docs["evidence"] = true;
    show(run.docs.contains("summary") ? "summary" : "run_meta");
  } else if (run.kind == "workbench") {
    keep("run", run_doc);
    keep("summary", read("summary.json"));
    config({"config.json", "spec.json"});
    run.docs["evidence"] = true;
    show("run");
  } else if (run.kind == "hpo") {
    if (!meta.isEmpty()) keep("meta", meta);
    const auto main = keep("study", read("study.json")) ? "study" : keep("hpo", read("hpo.json")) ? "hpo" : "meta";
    show(main);
    const auto saved = run.data.value("trials").toArray();
    run.docs["trials"] = saved.isEmpty() ? read_lines("trials.jsonl") : saved;
    if (!meta.isEmpty() || !run.docs.value("trials").toArray().isEmpty()) run.docs["evidence"] = true;
  } else if (run.kind == "lora_train") {
    if (!meta.isEmpty()) keep("meta", meta);
    if (!keep("summary", read("summary.json"))) keep("summary", read("train_summary.json"));
    keep("eval", read("eval.json"));
    const bool configured = config({"config.json", "adapter_config.json"}) || meta["params"].isObject() ||
                            any({"resolved_config.yaml", "dataset_config.toml"});
    static const QRegularExpression step(R"([-_](\d{4,6}|epoch\d+|step\d+)\.safetensors$)",
                                         QRegularExpression::CaseInsensitiveOption);
    QDirIterator saved(dir.path(), {"*.safetensors"}, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    while (configured && saved.hasNext()) {
      const auto file = dir.relativeFilePath(saved.next());
      if (!file.contains("key", Qt::CaseInsensitive) && !step.match(file).hasMatch()) run.docs["final_weights"] = true;
    }
    run.docs["evidence"] = true;
    show("meta");
  } else if (run.kind == "paper_bench") {
    for (const auto& name : files)
      if (run.docs.contains("result") || keep("result", result(name))) break;
    const auto suite = run.docs.value("result").toObject()["suite"].toString().trimmed();
    if (!suite.isEmpty()) run.name = suite;
    if (!run_doc.isEmpty()) keep("config", run_doc);
    if (records) run.docs["evidence"] = true;
    show("result");
  } else {
    run.data = read(picked).toObject();
  }
  keep("resolved_config", read("resolved_config.json"));
  for (auto name : {"metrics", "checkpoints"})
    if (exists(QString(name) + ".jsonl")) run.data[name] = read_lines(QString(name) + ".jsonl");
  if (run.kind == "hpo" && !run.data.value("metrics").toArray().isEmpty()) run.docs["evidence"] = true;
  run.notes.removeDuplicates();
  return run;
}

inline Run with_trial(Run study, int index) {
  const auto trial = study.docs.value("trials").toArray().at(index).toObject();
  study.docs["trial"] = trial;
  study.name += "/Trial " + QString::number(trial["index"].toInt(index));
  return study;
}

// ---- the record a view shows -------------------------------------------------

struct Record {
  QString kind, id, status, state, model, adapters, sampler, steps, guidance, seed;
  QStringList notes;
  QString summary() const {
    return QString("%1 · %2 · %3%4\nBase %5    Adapters / weights %6    Sampler %7    Steps %8    Guidance %9    Seed %10")
               .arg(format_label(kind), id, status, state.isEmpty() ? "" : " (" + state + ")", model, adapters, sampler,
                    steps, guidance, seed) +
           (notes.isEmpty() ? "" : "\n" + notes.join("\n"));
  }
};

inline Record project(const Run& run) {
  const auto doc = [&](const char* name) { return run.docs[QLatin1String(name)].toObject(); };
  const bool trial = run.docs.contains("trial");
  QJsonObject meta = doc("trial"), config;
  QString state;
  bool dry = false;
  for (auto name : {"study", "run", "meta", "summary", "run_meta", "result"}) {
    const auto saved = doc(name);
    if (state.isEmpty()) state = saved["status"].toString();
    dry = dry || saved["dry_run"].toBool() || saved["params"]["dry_run"].toBool();
    if (meta.isEmpty()) meta = saved;
  }
  const auto params = meta["params"].toObject();
  // Training stores the flattened resolved settings in meta.params.config.
  config = meta;
  for (auto source : {params, meta["base_config"].toObject(), doc("config"), params["config"].toObject(),
                      meta["resolved_config"].toObject(), doc("resolved_config")})
    for (auto it = source.begin(); it != source.end(); ++it) config[it.key()] = it.value();
  QString adapters = field(config, {"adapters", "loras", "lora"});
  if (config.contains("weights")) adapters += " · " + field(config, {"weights"});
  Record record{run.kind, run.name, judge(run), {},
                field(config, {"model.base_model", "base_model", "checkpoint", "ckpt_name", "model"}), adapters,
                field(config, {"sampler", "sampler_name"}), field(config, {"steps", "trainer.max_steps", "max_steps"}),
                field(config, {"guidance", "cfg", "cfg_scale"}), field(config, {"seed", "seeds"}), run.notes};
  if (record.id.isEmpty() || record.id == "unknown")
    record.id = QCryptographicHash::hash(QJsonDocument(run.data).toJson(QJsonDocument::Compact),
                                         QCryptographicHash::Sha256).toHex().left(20);
  // The recorded word stays visible where it says more than the status does.
  if (trial) record.state = "this trial: " + field(meta, {"status"});
  else if (state != record.status) record.state = state;
  if (dry) record.notes << "Dry run: a placeholder, not a measurement.";
  if (record.status == "unknown" && !run.kind.isEmpty() && !run.docs.contains("evidence"))
    record.notes << "This reply does not carry the run's own status. The files in its folder do.";
  return record;
}

inline Record project(const QJsonObject& row, const QString& kind = {}) { return project(reply_run(row, kind)); }

// ---- adapter files -----------------------------------------------------------

inline QString family(QString name) {
  name = name.toLower();
  if (name.contains("sdxl") || name.contains("sd_xl")) return "SDXL";
  if (name.contains("sd3")) return "SD3";
  if (name.contains("flux")) return "Flux";
  if (name.contains("sd1") || name.contains("v1-5") || name.contains("sd_v1")) return "SD 1";
  return {};
}

inline QString adapter_card(QFile& file, const QString& model) {
  // Eight-byte little-endian header length. Never map or deserialize the weights.
  if (!file.open(QIODevice::ReadOnly | QIODevice::Unbuffered)) return file.errorString();
  const auto prefix = file.read(8);
  const auto size = prefix.size() == 8 ? qFromLittleEndian<quint64>(prefix.constData()) : 0;
  if (!size || size > 16 * 1024 * 1024 || file.size() < qint64(size) + 8)
    return "Invalid or oversized safetensors header";
  auto header = QJsonDocument::fromJson(file.read(size));
  if (!header.isObject()) return "Invalid safetensors header";
  auto info = header.object()["__metadata__"].toObject();
  auto base = field(info, {"ss_base_model_version", "modelspec.architecture", "ss_sd_model_name", "base_model"});
  auto card = QString("Rank %1\nBase %2\nTriggers %3\nTraining note %4")
      .arg(field(info, {"ss_network_dim", "rank"}), base, field(info, {"trigger_words", "modelspec.trigger_phrase"}),
           field(info, {"ss_training_comment", "modelspec.description", "training_note"}));
  if (!family(model).isEmpty() && !family(base).isEmpty() && family(base) != family(model))
    card += "\nBase-family mismatch · " + family(model) + " run with " + family(base) + " adapter";
  return card;
}

using Curves = QMap<QString, QJsonArray>;
inline Curves series(const QJsonObject& data) {
  Curves result;
  const auto curves = data["curves"].toObject();
  for (auto i = curves.begin(); i != curves.end(); ++i)
    if (i.value().isArray()) result[i.key()] = i.value().toArray();
  for (const auto& metric : data["metrics"].toArray()) {
    auto row = metric.toObject();
    auto values = row.contains("values") ? row["values"].toObject() : row;
    if (!row["step"].isDouble()) continue;
    for (auto i = values.begin(); i != values.end(); ++i)
      if (i.key() != "step" && i.key() != "seq" && (i.value().isDouble() || i.value().isNull()))
        result[i.key()].append(QJsonArray{row["step"], i.value()});
  }
  for (const QJsonValue epoch : data["epochs"].toArray()) {
    for (const QJsonValue layer : epoch["layers"].toArray()) {
      if (epoch["epoch"].isDouble())
        result["Norm by epoch · " + layer["name"].toString()].append(QJsonArray{epoch["epoch"], layer["norm"]});
    }
  }
  return result;
}

inline QJsonObject checkpoint(const QJsonArray& rows, int step) {
  int previous = -1;
  QJsonObject result;
  for (const QJsonValue entry : rows) {
    int value = entry["step"].toInt(-1);
    if (value > previous && value <= step) {
      previous = value;
      result = entry.toObject();
    }
  }
  return result;
}
}  // namespace rp::dashboard::records
