#pragma once

// Read-only projection. Nothing in this layer writes run state or starts jobs.
#include <QCryptographicHash>
#include <QFile>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QtEndian>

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

struct Record {
  QString source, id, state, model, adapters, sampler, steps, guidance, seed;
  bool partial = true;
  QString summary() const {
    return QString("%1 · %2 · %3%4\nBase %5    Adapters / weights %6    Sampler %7    Steps %8    Guidance %9    Seed %10")
        .arg(source, id, state, partial ? " · partial" : "", model, adapters, sampler, steps, guidance, seed);
  }
};

inline Record project(const QJsonObject& row, QString format = {}) {
  const auto meta = row["meta"].isObject() ? row["meta"].toObject() : row;
  const auto schema = meta["schema"].toString();
  if (format.isEmpty()) {
    if (row.contains("trials") || row.contains("objective")) format = "Tuning";
    else if (schema.startsWith("rp-train-") || row.contains("curves")) format = "Training";
    else if (schema.startsWith("rp-benchmark-") || row.contains("bench")) format = "Paper bench";
    else if (row.contains("id") || row.contains("run_id")) format = "Workbench";
    else format = "Style lab";
  }
  auto id = field(row, {"id", "run_id", "run_name", "name"});
  if (id == "unknown")
    id = QCryptographicHash::hash(QJsonDocument(row).toJson(QJsonDocument::Compact), QCryptographicHash::Sha256)
             .toHex().left(20);
  auto state = field(row, {"status", "state"});
  if (state == "unknown") state = field(meta, {"status", "state"});
  const bool complete = QStringList{"done", "completed", "finished", "succeeded", "success", "complete"}
                            .contains(state.toLower()) && !row["partial"].toBool() &&
                        !meta["partial"].toBool() && !meta["dry_run"].toBool();
  const auto params = meta["params"].toObject();
  // Training stores the flattened resolved settings in meta.params.config.
  QJsonObject config = meta;
  for (auto source : {params, meta["base_config"].toObject(), row["config"].toObject(),
                      params["config"].toObject(), meta["resolved_config"].toObject(),
                      row["resolved_config"].toObject()})
    for (auto it = source.begin(); it != source.end(); ++it) config[it.key()] = it.value();
  QString adapters = field(config, {"adapters", "loras", "lora"});
  if (config.contains("weights")) adapters += " · " + field(config, {"weights"});
  return {format, id, state, field(config, {"model.base_model", "base_model", "checkpoint", "ckpt_name", "model"}),
          adapters, field(config, {"sampler", "sampler_name"}),
          field(config, {"steps", "trainer.max_steps", "max_steps"}), field(config, {"guidance", "cfg", "cfg_scale"}),
          field(config, {"seed", "seeds"}), !complete};
}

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
