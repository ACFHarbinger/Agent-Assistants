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
#include <optional>

namespace rp::dashboard::records {

// A saved value as text; empty when it is missing or null. [name, weight] pairs read "name × weight".
inline QString value_text(const QJsonValue& value) {
  if (value.isObject()) return QString::fromUtf8(QJsonDocument(value.toObject()).toJson(QJsonDocument::Compact));
  if (!value.isArray()) return value.toVariant().toString().trimmed();
  const auto list = value.toArray();
  QStringList items;
  for (const auto& item : list) {
    const auto pair = item.toArray();
    if (pair.size() == 2 && pair.at(0).isString() && pair.at(1).isDouble())
      items << pair.at(0).toString() + " × " + value_text(pair.at(1));
    else if (item.isArray() || item.isObject())
      return QString::fromUtf8(QJsonDocument(list).toJson(QJsonDocument::Compact));
    else if (const auto text = value_text(item); !text.isEmpty())
      items << text;
    else
      items << (item.isNull() ? "none" : "(empty)");
  }
  return items.isEmpty() ? "none" : items.join(", ");
}

// The same for a list of settings, where a saved null or empty text says something: it switches a
// block off, or blanks a prompt. Empty only when nothing was saved.
inline QString saved_text(const QJsonValue& value) {
  if (value.isUndefined()) return {};
  const auto text = value_text(value);
  return !text.isEmpty() ? text : value.isNull() ? "none" : "(empty)";
}

inline QString field(const QJsonObject& object, std::initializer_list<const char*> names) {
  for (auto name : names)
    if (const auto text = value_text(object[name]); !text.isEmpty()) return text;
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

// A score is a number. In a summary's dev and eval blocks it may also be a [low, high] pair.
inline bool scored(const QJsonObject& scores, bool pairs) {
  for (auto name : {"composite_score", "dino_style_cos", "dino_cos", "siglip_cos", "dino_style_mmd2", "dino_mmd2",
                    "siglip_mmd2", "cel_low_zdist"}) {
    const auto value = scores[name];
    const auto pair = value.toArray();
    if (value.isDouble() || (pairs && pair.size() == 2 && pair.at(1).isDouble())) return true;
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
    const bool measured = has("scores") || scored(summary["dev"].toObject(), true) ||
                          scored(summary["eval"].toObject(), true) ||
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
    for (const QJsonValue trial : trials) failed += trial.isObject() && trial["status"].toString() != "ok";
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
  if (kind == "workbench" && !row["config"].isObject() && !meta["params"].isObject())
    run.notes << "This reply does not carry the run's saved settings. The files in its folder may.";
  return run;
}

inline constexpr qint64 max_document = 32 * 1024 * 1024;

// Python writes NaN and Infinity, which are not JSON. They are read as null, a gap in a curve.
// Unlike Qt, it takes no byte order mark before JSON.
inline QJsonDocument parse_document(QByteArray text) {
  if (text.startsWith("\xEF\xBB\xBF")) return {};
  auto parsed = QJsonDocument::fromJson(text);
  if (parsed.isNull() && (text.contains("NaN") || text.contains("Infinity"))) {
    static const QRegularExpression bare(R"((?<=[:\[,\s])(NaN|-?Infinity)(?=\s*[,\]}]))");
    parsed = QJsonDocument::fromJson(QString::fromUtf8(text).replace(bare, "null").toUtf8());
  }
  return parsed;
}

// What the records of an unfinished paper-bench suite tried, in the order they were written.
inline QJsonObject tried(const QJsonArray& records) {
  QJsonObject out;
  for (const auto& [name, column] : {std::pair{"methods", "method"}, std::pair{"instances", "instance"},
                                     std::pair{"budgets", "budget"}, std::pair{"seeds", "seed"}}) {
    QJsonArray values;
    for (const QJsonValue row : records)
      if (const auto value = row[column]; !value.isUndefined() && !value.isNull() && !values.contains(value))
        values.append(value);
    if (!values.isEmpty()) out[name] = values;
  }
  return out;
}

// Dotted names of what two configs save differently. All shots share one "*", as in a study's params.
inline void differences(const QJsonValue& a, const QJsonValue& b, const QString& name, QStringList& found) {
  if (!a.isObject() || !b.isObject()) {
    if (a != b && !found.contains(name)) found << name;
    return;
  }
  auto keys = a.toObject().keys() + b.toObject().keys();
  keys.removeDuplicates();
  for (const auto& key : keys)
    differences(a[key], b[key], name.isEmpty() ? key : name + "." + (name == "shots" ? "*" : key), found);
}

// The run in the folder of the picked file, recognised the way the projector does. Like the
// projector, this follows no symlink and opens no file with "key" in its name.
inline Run read_run(const QString& path) {
  const QDir dir(QFileInfo(path).canonicalPath());
  const auto files = dir.entryList(QDir::Files | QDir::NoSymLinks, QDir::Name);
  const auto exists = [&](const QString& name) { return files.contains(name) && !name.contains("key", Qt::CaseInsensitive); };
  Run run{{}, dir.dirName(), {}, {}, {}};
  if (QFileInfo(path).isSymLink()) return run;
  QStringList broken;  // documents that are there but could not be read, unlike one that holds a list or null
  const auto open = [&](QFile& file) {
    if (file.size() <= max_document && file.open(QIODevice::ReadOnly)) return true;
    run.notes << QFileInfo(file).fileName() + " is unreadable or larger than 32 MiB, so it was left out.";
    return false;
  };
  const auto read = [&](const QString& name) -> QJsonValue {
    if (!exists(name)) return QJsonValue::Undefined;
    QFile file(dir.filePath(name));
    const auto text = open(file) ? file.readAll() : QByteArray();
    const auto parsed = parse_document(text);
    if (parsed.isObject()) return parsed.object();
    // Qt reads a bare null, number or text only inside a list.
    if (parsed.isNull() && parse_document("[" + text + "]").array().size() != 1) broken << name;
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
    if (bad) run.notes << QString("%1 has %2 unreadable line%3, left out here.").arg(name).arg(bad).arg(bad == 1 ? "" : "s");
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
  // The name is enough to know the format, so here one with "key" in it counts.
  const bool trained = std::any_of(files.begin(), files.end(), [](const QString& name) {
    return name.endsWith(".safetensors", Qt::CaseInsensitive);
  });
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
  const auto run_doc = read("run.json"), meta = read("meta.json");
  const bool records = std::any_of(files.begin(), files.end(), [&](const QString& name) {
    return name.endsWith(".jsonl") && name != "metrics.jsonl" && exists(name);
  });
  if (exists("run.json")) {
    const bool raw = run_doc.isObject() && run_doc["id"].toString().trimmed().isEmpty() && records;
    run.kind = raw ? "paper_bench" : "workbench";
  } else if (any({"study.json", "hpo.json", "trials.jsonl"}) || meta["kind"].toString() == "hpo") {
    run.kind = "hpo";
  } else if (meta["schema"].toString() == "rp-train-run@1" || meta["kind"].toString() == "lora" || trained ||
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

  // The first readable config stands, as in the projector. Say when it was not the first choice.
  const auto config = [&](std::initializer_list<const char*> names) {
    const QString first = *names.begin();
    for (auto name : names) {
      if (!keep("config", read(name))) continue;
      if (name != first)
        run.notes << QString("%1 is %2, so the settings are from %3.")
                         .arg(first, exists(first) ? "unreadable" : "missing", name);
      return true;
    }
    return false;
  };
  const auto read_trials = [&](const QJsonArray& saved) {
    run.docs["trials"] = saved.isEmpty() ? read_lines("trials.jsonl") : saved;
  };
  const auto show = [&](const char* name) { run.data = run.docs.value(QLatin1String(name)).toObject(); };
  if (run.kind == "style_lab") {
    keep("summary", read("summary.json"));
    keep("significance", read("significance.json"));
    const auto benchmark = read("run_meta.json");
    if (benchmark["schema"].toString() == "rp-benchmark-run@1") keep("run_meta", benchmark);
    for (const auto& name : scores)
      if (scored(read(name).toObject(), false)) run.docs["scores"] = true;
    const bool configured = config({"config.json", "config_used.json", "baseline_config.json"});
    if (const auto used = read("config_used.json"); exists("config.json") && configured && used.isObject()) {
      // Where they differ, the graphs saved with the run match config.json.
      QStringList found;
      differences(run.docs.value("config"), used, {}, found);
      std::stable_partition(found.begin(), found.end(), [](const QString& name) { return !name.startsWith("shots."); });
      if (!found.isEmpty())
        run.notes << "config.json and config_used.json disagree on " + found.join(", ") + ". The settings are from config.json.";
    }
    if (configured || run.docs.contains("scores") || run.docs.contains("run_meta") || any({"change.txt", "run.log"}) ||
        dir.exists("images") || dir.exists("t1") || dir.exists("graphs") ||
        broken.contains("summary.json"))
      run.docs["evidence"] = true;
    show(run.docs.contains("summary") ? "summary" : "run_meta");
  } else if (run.kind == "workbench") {
    keep("run", run_doc);
    keep("summary", read("summary.json"));
    const bool configured = config({"config.json", "spec.json"});
    show("run");
    // A study launched from the Workbench keeps its trials beside run.json, which has its status.
    if (keep("study", read("study.json"))) read_trials(run.docs.value("study")["trials"].toArray());
    if (run_doc.isObject() || configured || broken.contains("run.json") || !read_lines("metrics.jsonl").isEmpty() ||
        run.docs.value("study")["best"]["objective"].isDouble() ||
        std::any_of(scores.begin(), scores.end(), [&](auto& name) { return scored(read(name).toObject(), false); }))
      run.docs["evidence"] = true;
  } else if (run.kind == "hpo") {
    keep("meta", meta);
    const auto main = keep("study", read("study.json")) ? "study" : keep("hpo", read("hpo.json")) ? "hpo" : "meta";
    show(main);
    read_trials(run.data.value("trials").toArray());
    if (meta.isObject() || !run.docs.value("trials").toArray().isEmpty()) run.docs["evidence"] = true;
  } else if (run.kind == "lora_train") {
    keep("meta", meta);
    if (!keep("summary", read("summary.json"))) keep("summary", read("train_summary.json"));
    keep("eval", read("eval.json"));
    // The projector takes the YAML before the JSON files, and the TOML after them. Neither is read
    // here, so one it could not parse counts as a config here and not there.
    bool configured = meta["params"].isObject();
    const bool json = !configured && config({"config.json", "adapter_config.json"});
    for (auto name : {"resolved_config.yaml", "dataset_config.toml"}) {
      const bool yaml = QString(name).endsWith(".yaml");
      if (!configured && exists(name) && (yaml || !json))
        run.notes << QString(json ? "%1 also holds settings, which this view does not read."
                                  : "The settings are in %1, which this view does not read.").arg(name);
      configured = configured || (exists(name) && (yaml || !json));
    }
    configured = configured || json;
    static const QRegularExpression step(R"([-_](\d{4,6}|epoch\d+|step\d+)\.safetensors$)",
                                         QRegularExpression::CaseInsensitiveOption);
    QDirIterator saved(dir.path(), {"*.safetensors"}, QDir::Files | QDir::NoSymLinks, QDirIterator::Subdirectories);
    bool saved_weights = false;
    while (saved.hasNext()) {
      const auto file = dir.relativeFilePath(saved.next());
      if (file.contains("key", Qt::CaseInsensitive)) continue;
      saved_weights = true;
      if (configured && !step.match(file).hasMatch()) run.docs["final_weights"] = true;
    }
    if (configured || meta.isObject() || broken.contains("meta.json") || !weights.isEmpty() || saved_weights ||
        read("trainer_state.json").isObject() || !read_lines("metrics.jsonl").isEmpty())
      run.docs["evidence"] = true;
    show("meta");
  } else if (run.kind == "paper_bench") {
    for (const auto& name : files)
      if (run.docs.contains("result") || keep("result", result(name))) break;
    const auto suite = run.docs.value("result").toObject()["suite"].toString().trimmed();
    if (!suite.isEmpty()) run.name = suite;
    if (!run_doc.toObject().isEmpty()) keep("config", run_doc);
    else if (!run.docs.contains("result")) keep("config", tried(read_lines("records.jsonl")));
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
  QStringList settings;  // every other saved setting, one a line: the run's, then each shot's and seed's
  QString summary() const {
    return QString("%1 · %2 · %3%4\nBase %5    Adapters / weights %6    Sampler %7    Steps %8    Guidance %9    Seed %10")
               .arg(format_label(kind), id, status, state.isEmpty() ? "" : " (" + state + ")", model, adapters, sampler,
                    steps, guidance, seed) +
           (notes.isEmpty() ? "" : "\n" + notes.join("\n"));
  }
};

// The configs a run was saved with, the highest first. A setting in one stands for the same setting,
// under any of its names, in those below it.
class Settings {
 public:
  void add(const QJsonObject& saved) {
    QJsonObject defaults = saved["workflow_defaults"].toObject(), rest;
    for (auto it = saved.begin(); it != saved.end(); ++it) {
      // A study names its settings by path: workflow_defaults.cfg, shots.*.ipadapter_weight.
      const auto path = it.key().split('.');
      if (it.key() == "shots" && it.value().isObject()) add_shots(it.value().toObject());
      else if (path.size() > 2 && path[0] == "shots")
        add_line(path[1] == "*" ? "every shot" : path[1], path.mid(2).join('.'), it.value());
      else if (path.size() > 1 && path[0] == "workflow_defaults") defaults[path.mid(1).join('.')] = it.value();
      else if (it.key() != "workflow_defaults" || !it.value().isObject()) rest[it.key()] = it.value();
    }
    for (const auto& layer : {defaults, rest})
      if (!layer.isEmpty()) layers_ << layer;
  }
  // The effective value under any of these names. It is then left out of lines(). A null or empty
  // one names no model, sampler or number, so the search goes on to the other names; but it does
  // stand over a value that a lower config saved under the same name. For `adapters` it means none.
  QString take(std::initializer_list<const char*> names) { return take_from(names).value_or("unknown"); }
  // With the strength that stands. A trial may tune the strength alone, in a config of its own, so
  // the two are looked up apart. In a list of [name, weight] pairs each adapter has its own.
  QString take_adapters(std::initializer_list<const char*> names, std::initializer_list<const char*> weights) {
    const auto adapters = take_from(names, true).value_or("unknown");
    if (adapters == "unknown" || adapters == "none" || adapters.contains(" × ")) return adapters;
    const auto strength = take_from(weights);
    return strength && *strength != "none" ? adapters + " × " + *strength : adapters;
  }
  // Everything else that was saved, with a value that another one of its name stands over.
  QStringList lines() const {
    QStringList out;
    auto seen = taken_;
    for (const auto& layer : layers_)
      for (auto it = layer.begin(); it != layer.end(); ++it) {
        const auto text = saved_text(it.value());
        const bool again = seen.contains(it.key());
        if (again && seen[it.key()] == text) continue;
        if (!again) seen[it.key()] = text;
        out << (again ? "also saved: " : "") + it.key() + " " + text;
      }
    return out + shots_;
  }

 private:
  std::optional<QString> take_from(std::initializer_list<const char*> names, bool empty_is_none = false) {
    QMap<QString, QString> empty;  // names saved without a value so far, as they are shown
    for (const auto& layer : layers_) {
      QString none;  // the name that says there is none
      for (const QString name : names) {
        const auto value = layer.value(name);
        // Style-lab `guidance` is a block, or a list of them; the scale is `cfg`.
        const bool block = value.isObject() || (value.isArray() && name == "guidance");
        if (block || value.isUndefined()) continue;
        const auto text = value_text(value);
        const bool list = value.isArray() && value.toArray().isEmpty();
        if (!text.isEmpty() && !list && !empty.contains(name)) {
          taken_[name] = text;
          return text;
        }
        if (none.isEmpty() && (list || empty_is_none || empty.contains(name))) none = name;
        if (!empty.contains(name)) empty[name] = saved_text(value);
      }
      if (none.isEmpty()) continue;
      taken_[none] = empty[none];
      return "none";
    }
    return std::nullopt;
  }
  void add_line(const QString& where, const QString& name, const QJsonValue& value) {
    shots_ << where + " · " + name + " " + saved_text(value);
  }
  void add_shots(const QJsonObject& shots) {
    for (auto shot = shots.begin(); shot != shots.end(); ++shot) {
      if (!shot.value().isObject()) shots_ << shot.key() + " " + saved_text(shot.value());
      const auto values = shot.value().toObject();
      for (auto it = values.begin(); it != values.end(); ++it)
        if (it.key() != "seed_overrides" || !it.value().isObject()) add_line(shot.key(), it.key(), it.value());
      const auto seeds = values["seed_overrides"].toObject();
      for (auto seed = seeds.begin(); seed != seeds.end(); ++seed) {
        if (!seed.value().isObject()) shots_ << shot.key() + ", seed " + seed.key() + " " + saved_text(seed.value());
        const auto block = seed.value().toObject();
        for (auto it = block.begin(); it != block.end(); ++it)
          add_line(shot.key() + ", seed " + seed.key(), it.key(), it.value());
      }
    }
  }
  QList<QJsonObject> layers_;
  QMap<QString, QString> taken_;
  QStringList shots_;
};

inline Record project(const Run& run) {
  const auto doc = [&](const char* name) { return run.docs[QLatin1String(name)].toObject(); };
  const auto trial = doc("trial"), study = doc("study");
  auto params = doc("meta")["params"].toObject();
  QString state;
  bool dry = false;
  Settings settings;
  settings.add(doc("resolved_config"));
  settings.add(trial["params"].toObject());
  settings.add(params.take("config").toObject());  // Training keeps its flattened resolved settings here.
  settings.add(params);
  settings.add(doc("config"));
  settings.add(doc("result")["protocol"].toObject());
  if (!study.isEmpty()) {
    // The study's own seed drives its search; `seeds` are the ones each trial ran.
    QJsonObject search;
    for (auto [name, saved] : {std::pair{"seeds", "seeds"}, std::pair{"study seed", "seed"}, std::pair{"strategy", "strategy"},
                               std::pair{"strategy_cfg", "strategy_cfg"}, std::pair{"evaluator", "evaluator"},
                               std::pair{"budget", "budget"}, std::pair{"shot_ids", "shot_ids"}})
      if (study.contains(saved)) search[name] = study[saved];
    settings.add(search);
  }
  if (run.kind == "workbench") state = doc("run")["status"].toString();
  for (auto name : {"study", "hpo", "run", "meta", "summary", "run_meta", "result"}) {
    const auto saved = doc(name);
    const bool part = run.kind == "workbench" && saved == study;  // of the run, whose status it does not have
    if (state.isEmpty() && !part) state = saved["status"].toString();
    dry = dry || saved["dry_run"].toBool() || saved["params"]["dry_run"].toBool();
    if (saved.isEmpty() || saved == study) continue;
    QJsonObject own;
    for (auto setting : {"base_model", "seeds", "backend", "workflow", "method", "metric", "direction", "suite", "paper",
                         "task", "git_rev", "env", "methods"})
      if (!saved[setting].isUndefined()) own[setting] = saved[setting];
    settings.add(own);
  }
  Record record{run.kind, run.name, judge(run), {},
                settings.take({"model.base_model", "base_model", "ckpt", "ckpt_name", "checkpoint", "model"}),
                settings.take_adapters({"adapters", "loras", "lora"}, {"weights", "lora_strength"}),
                settings.take({"sampler", "sampler_name"}),
                settings.take({"steps", "trainer.max_steps", "max_steps"}),
                settings.take({"guidance", "cfg", "cfg_scale"}),
                settings.take({"seeds", "seed"}), run.notes, settings.lines()};
  for (auto name : {"run", "meta"})
    for (const auto& change : doc(name)["overrides"].toArray()) record.settings << "launch override " + change.toString();
  if (record.id.isEmpty() || record.id == "unknown")
    record.id = QCryptographicHash::hash(QJsonDocument(run.data).toJson(QJsonDocument::Compact),
                                         QCryptographicHash::Sha256).toHex().left(20);
  // The recorded word stays visible where it says more than the status does.
  if (!trial.isEmpty()) record.state = "this trial: " + field(trial, {"status"});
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
