#include "screens/figure_lab/screen/figure_lab_api.hpp"

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonValue>
#include <QRegularExpression>
#include <QUrl>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::figure_lab {
namespace {

QString encoded(const QString& value) { return QString::fromLatin1(QUrl::toPercentEncoding(value)); }

QString text_or_empty(const QJsonValue& v) { return v.isString() ? v.toString() : QString(); }

// Rounded for the JSON a person reads later; 4 decimals keep sub-millimetre detail.
double rounded(double v) { return std::round(v * 10000.0) / 10000.0; }

constexpr int kMaxReasons = 16;     // store.py READING reasons limit
constexpr int kMaxReasonLen = 300;  // per line

}  // namespace

// ---- replies -------------------------------------------------------------------------------

LabReply read_lab_reply(const ApiResponse& response, const QString& what) {
  LabReply out;
  out.status = response.status;
  out.bytes = response.raw_body;
  const QJsonDocument doc = QJsonDocument::fromJson(response.raw_body);
  if (doc.isObject()) out.json = doc.object();
  if (response.status <= 0) {
    out.error = QStringLiteral("The control server did not answer (%1)")
                    .arg(response.transport_error.isEmpty() ? QStringLiteral("no connection")
                                                            : response.transport_error);
    return out;
  }
  if (response.status >= 200 && response.status < 300) {
    out.ok = true;
    return out;
  }
  const QString said = out.json.value(QStringLiteral("error")).toString();
  if (!said.isEmpty()) {
    out.error = QStringLiteral("%1: %2 (HTTP %3)").arg(what, said).arg(response.status);
  } else if (response.status == 404) {
    out.error = QStringLiteral("%1: not found (HTTP 404). The control server may be too old "
                               "for Figure Lab; restart it from an up-to-date checkout.")
                    .arg(what);
  } else if (response.status == 401 || response.status == 403) {
    out.error = QStringLiteral("%1: not allowed (HTTP %2). Sign in to the control server.")
                    .arg(what)
                    .arg(response.status);
  } else {
    out.error = QStringLiteral("%1: HTTP %2").arg(what).arg(response.status);
  }
  return out;
}

// ---- paths ---------------------------------------------------------------------------------

QString subjects_path() { return QStringLiteral("/figure-lab/subjects"); }

QString landmarks_get_path(const QString& id, const QString& asset) {
  return QStringLiteral("/figure-lab/landmarks?id=%1&asset=%2").arg(encoded(id), encoded(asset));
}

QString landmarks_post_path() { return QStringLiteral("/figure-lab/landmarks"); }

QString proposals_path() { return QStringLiteral("/figure-lab/proposals"); }

QString proposals_get_path(const QString& id) {
  return QStringLiteral("/figure-lab/proposals?id=%1").arg(encoded(id));
}

QString traitmap_path(const QString& x, const QString& y, const QString& split) {
  QString out = QStringLiteral("/figure-lab/traitmap?x=%1&y=%2").arg(encoded(x), encoded(y));
  if (!split.isEmpty()) out += QStringLiteral("&split=") + encoded(split);
  return out;
}

QString art_request_path(const QString& art_url, bool safe) {
  if (!safe || art_url.contains(QStringLiteral("safe="))) return art_url;
  return art_url + (art_url.contains(QLatin1Char('?')) ? QStringLiteral("&safe=1")
                                                       : QStringLiteral("?safe=1"));
}

// ---- subjects ------------------------------------------------------------------------------

namespace {

CardTargets parse_targets(const QJsonObject& t, const QString& id) {
  CardTargets out;
  out.id = id.toStdString();
  const QJsonValue h = t.value(QStringLiteral("height_cm"));
  if (h.isDouble() && h.toDouble() > 0) out.height_cm = h.toDouble();
  out.height_class = text_or_empty(t.value(QStringLiteral("height_class"))).toStdString();
  out.build = text_or_empty(t.value(QStringLiteral("build"))).toStdString();
  out.bust_grade = text_or_empty(t.value(QStringLiteral("bust"))).toStdString();
  return out;
}

}  // namespace

QVector<Subject> parse_subjects(const QJsonObject& reply) {
  QVector<Subject> out;
  for (const QJsonValue& v : reply.value(QStringLiteral("subjects")).toArray()) {
    const QJsonObject o = v.toObject();
    Subject s;
    s.id = o.value(QStringLiteral("id")).toString();
    if (s.id.isEmpty()) continue;
    s.name = o.value(QStringLiteral("name")).toString();
    if (s.name.isEmpty()) s.name = s.id;
    s.category = o.value(QStringLiteral("category")).toString();
    const QJsonObject t = o.value(QStringLiteral("targets")).toObject();
    s.targets = parse_targets(t, s.id);
    const QJsonValue hh = o.contains(QStringLiteral("head_heights"))
                              ? o.value(QStringLiteral("head_heights"))
                              : t.value(QStringLiteral("head_heights"));
    if (hh.isDouble() && hh.toDouble() > 0) s.head_heights = hh.toDouble();
    for (const QJsonValue& c : o.value(QStringLiteral("concepts")).toArray()) {
      const QJsonObject co = c.toObject();
      ConceptRef ref;
      ref.form = co.value(QStringLiteral("form")).toString(QStringLiteral("base"));
      ref.lock = co.value(QStringLiteral("lock")).toInt(0);
      ref.expression = text_or_empty(co.value(QStringLiteral("expression")));
      ref.art_url = co.value(QStringLiteral("art_url")).toString();
      static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
      const QString sha = co.value(QStringLiteral("sha256")).toString().toLower();
      if (hex.match(sha).hasMatch()) ref.sha256 = sha;
      if (!ref.art_url.isEmpty()) s.concepts.push_back(ref);
    }
    for (const QJsonValue& m : o.value(QStringLiteral("models")).toArray()) {
      const QJsonObject mo = m.toObject();
      ModelRef ref;
      ref.maker = mo.value(QStringLiteral("maker")).toString();
      ref.file = mo.value(QStringLiteral("file")).toString();
      ref.url = mo.value(QStringLiteral("url")).toString();
      ref.bytes = static_cast<qint64>(mo.value(QStringLiteral("bytes")).toDouble(0));
      if (!ref.url.isEmpty()) s.models.push_back(ref);
    }
    if (o.value(QStringLiteral("lineup_height_cm")).isDouble()) {
      s.lineup_height_cm = o.value(QStringLiteral("lineup_height_cm")).toDouble();
    }
    for (const QJsonValue& f : o.value(QStringLiteral("forms")).toArray()) {
      const QJsonObject fo = f.toObject();
      FormRef form;
      form.id = fo.value(QStringLiteral("id")).toString();
      form.kind = fo.value(QStringLiteral("kind")).toString();
      form.label = fo.value(QStringLiteral("label")).toString();
      form.targets = parse_targets(fo.value(QStringLiteral("targets")).toObject(), form.id);
      if (!form.id.isEmpty()) s.forms.push_back(form);
    }
    out.push_back(s);
  }
  return out;
}

QString height_text(const CardTargets& targets) {
  if (!targets.height_cm) return QStringLiteral("-");
  return QStringLiteral("%1 cm").arg(*targets.height_cm, 0, 'f', 0);
}

QString grades_text(const CardTargets& targets) {
  QStringList parts;
  parts << (targets.height_class.empty() ? QStringLiteral("-")
                                         : QString::fromStdString(targets.height_class));
  parts << (targets.build.empty() ? QStringLiteral("-") : QString::fromStdString(targets.build));
  parts << QStringLiteral("bust ") +
               (targets.bust_grade.empty() ? QStringLiteral("-")
                                           : QString::fromStdString(targets.bust_grade));
  return parts.join(QStringLiteral(", "));
}

// ---- asset keys ----------------------------------------------------------------------------

QString concept_asset_key(const ConceptRef& ref, bool side) {
  static const QRegularExpression form(QStringLiteral("^[a-z][a-z0-9]*(?:_[a-z0-9]+)*$"));
  if (!form.match(ref.form).hasMatch() || ref.lock < 0 || ref.lock > 9999) return {};
  return QStringLiteral("concept:%1:%2:%3")
      .arg(ref.form)
      .arg(ref.lock)
      .arg(side ? QStringLiteral("side") : QStringLiteral("front"));
}

QString model_asset_key(const ModelRef& model) {
  static const QRegularExpression maker(QStringLiteral("^[a-z0-9]+(?:-[a-z0-9]+)*$"));
  static const QRegularExpression file(QStringLiteral("^[A-Za-z0-9][A-Za-z0-9_.-]{0,127}\\.glb$"));
  if (!maker.match(model.maker).hasMatch() || !file.match(model.file).hasMatch()) return {};
  return QStringLiteral("model:%1:%2").arg(model.maker, model.file);
}

// ---- profile and readings ------------------------------------------------------------------

QJsonObject profile_json(const FigureProfile& profile) {
  QJsonObject band_at;
  QJsonObject bands;
  for (Band b : kBands) {
    const auto i = static_cast<std::size_t>(b);
    band_at.insert(QString::fromLatin1(band_name(b)), rounded(profile.band_at[i]));
    bands.insert(QString::fromLatin1(band_name(b)),
                 QJsonObject{{QStringLiteral("width"), rounded(profile.bands[i].width)},
                             {QStringLiteral("depth"), rounded(profile.bands[i].depth)}});
  }
  return {{QStringLiteral("height_scale"), rounded(profile.height_scale)},
          {QStringLiteral("falloff"), rounded(profile.falloff)},
          {QStringLiteral("band_at"), band_at},
          {QStringLiteral("bands"), bands}};
}

QJsonObject reading_json(const Measurement& m, ScaleBasis basis, bool width, bool depth,
                         bool placed) {
  QJsonObject out;
  const bool scaled = basis != ScaleBasis::None;
  auto cm = [scaled](const std::optional<double>& v) -> QJsonValue {
    if (!scaled || !v) return QJsonValue(QJsonValue::Null);
    return rounded(*v);
  };
  if (width) {
    out.insert(QStringLiteral("width_units"), rounded(std::max(0.0, m.width_units)));
    out.insert(QStringLiteral("width_cm"), cm(m.width_cm));
  }
  if (depth) {
    out.insert(QStringLiteral("depth_units"), rounded(std::max(0.0, m.depth_units)));
    out.insert(QStringLiteral("depth_cm"), cm(m.depth_cm));
  }
  out.insert(QStringLiteral("confidence"), QString::fromLatin1(confidence_name(m.confidence)));
  out.insert(QStringLiteral("scale_basis"), QString::fromLatin1(scale_basis_name(basis)));
  // Codex F4: say where the station came from. A placed landmark is marked; a default band
  // height is a proxy.
  out.insert(QStringLiteral("station_source"),
             placed ? QStringLiteral("marked") : QStringLiteral("proxy"));
  QJsonArray reasons;
  for (const std::string& r : m.reasons) {
    if (reasons.size() >= kMaxReasons) break;
    reasons.append(QString::fromStdString(r).left(kMaxReasonLen));
  }
  out.insert(QStringLiteral("reasons"), reasons);
  return out;
}

QJsonObject proposal_body(const QString& id, const QString& asset, const QString& note,
                          const FigureProfile& profile, const ViewReadings& readings) {
  QJsonObject before;
  QJsonObject after;
  for (Band b : kBands) {
    const ScreenReading& r = readings.bands[static_cast<std::size_t>(b)];
    if (!r.present) continue;
    before.insert(QString::fromLatin1(band_name(b)), r.before_json);
    after.insert(QString::fromLatin1(band_name(b)), r.after_json);
  }
  const QString basis = readings.basis.isEmpty() ? QStringLiteral("none") : readings.basis;
  before.insert(QStringLiteral("scale_basis"), basis);
  after.insert(QStringLiteral("scale_basis"), basis);
  if (!readings.ratios_before.isEmpty()) before.insert(QStringLiteral("ratios"), readings.ratios_before);
  if (!readings.ratios_after.isEmpty()) after.insert(QStringLiteral("ratios"), readings.ratios_after);
  QJsonObject shot{{QStringLiteral("camera_preset"), QStringLiteral("front")},
                   {QStringLiteral("station_fractions"),
                    QJsonObject{{QStringLiteral("bust"), rounded(profile.band_at[0])},
                                {QStringLiteral("waist"), rounded(profile.band_at[1])},
                                {QStringLiteral("hips"), rounded(profile.band_at[2])}}}};
  return {{QStringLiteral("id"), id},
          {QStringLiteral("asset"), asset},
          {QStringLiteral("note"), note.left(2000)},
          {QStringLiteral("profile"), profile_json(profile)},
          {QStringLiteral("before"), before},
          {QStringLiteral("after"), after},
          {QStringLiteral("shot"), shot}};
}

QJsonObject landmarks_body(const QString& id, const QString& asset, const QString& view,
                           const QJsonObject& canvas_json, const QSize& image_size,
                           const QString& sha256) {
  QJsonObject out;
  // Only the contract's landmark fields come from the canvas.
  for (const char* key : {"frame", "bands", "placed"}) {
    const QString k = QString::fromLatin1(key);
    if (canvas_json.contains(k)) out.insert(k, canvas_json.value(k));
  }
  out.insert(QStringLiteral("id"), id);
  out.insert(QStringLiteral("asset"), asset);
  out.insert(QStringLiteral("view"), view);
  if (image_size.width() > 0 && image_size.height() > 0) {
    out.insert(QStringLiteral("image_size"),
               QJsonObject{{QStringLiteral("width"), image_size.width()},
                           {QStringLiteral("height"), image_size.height()}});
  }
  static const QRegularExpression hex(QStringLiteral("^[0-9a-f]{64}$"));
  if (hex.match(sha256).hasMatch()) out.insert(QStringLiteral("sha256"), sha256);
  out.insert(QStringLiteral("tool_version"), QStringLiteral("figure-lab-screen 1"));
  out.insert(QStringLiteral("root"), QStringLiteral("repo"));
  out.insert(QStringLiteral("station_source"), QStringLiteral("marked"));
  out.insert(QStringLiteral("confidence"), QStringLiteral("good"));
  if (asset.startsWith(QStringLiteral("concept:"))) {
    const QStringList parts = asset.split(QLatin1Char(':'));
    if (parts.size() >= 2) out.insert(QStringLiteral("form"), parts[1]);
    out.insert(QStringLiteral("pose"), view == QStringLiteral("side") ? QStringLiteral("side")
                                                                      : QStringLiteral("front"));
  } else {
    out.insert(QStringLiteral("form"), QStringLiteral("base"));
    out.insert(QStringLiteral("pose"), QStringLiteral("front"));
  }
  return out;
}

QString landmarks_mismatch(const QJsonObject& stored, const QString& sha256, const QSize& image_size) {
  QStringList why;
  const QJsonValue sha = stored.value(QStringLiteral("sha256"));
  if (sha.isString() && !sha256.isEmpty() && sha.toString().compare(sha256, Qt::CaseInsensitive) != 0) {
    why << QStringLiteral("another sha256 (%1..., this image %2...)")
               .arg(sha.toString().left(12), sha256.left(12));
  }
  const QJsonValue size = stored.value(QStringLiteral("image_size"));
  if (size.isObject() && image_size.isValid()) {
    const int w = size.toObject().value(QStringLiteral("width")).toInt(-1);
    const int h = size.toObject().value(QStringLiteral("height")).toInt(-1);
    if (w != image_size.width() || h != image_size.height()) {
      why << QStringLiteral("another size (%1x%2, this image %3x%4)")
                 .arg(w)
                 .arg(h)
                 .arg(image_size.width())
                 .arg(image_size.height());
    }
  }
  return why.join(QStringLiteral(" and "));
}

bool landmarks_checked(const QJsonObject& stored) {
  return stored.value(QStringLiteral("sha256")).isString() ||
         stored.value(QStringLiteral("image_size")).isObject();
}

QString proposal_reply_text(const LabReply& reply) {
  if (!reply.ok) return reply.error;
  const QString name = reply.json.value(QStringLiteral("proposal")).toString();
  const QString state = reply.json.value(QStringLiteral("state")).toString();
  if (name.isEmpty()) return QStringLiteral("The server stored the proposal (HTTP %1).").arg(reply.status);
  return QStringLiteral("Stored proposal %1 (%2). No card was changed; Overseer Cross judges it.")
      .arg(name, state.isEmpty() ? QStringLiteral("draft") : state);
}

// ---- ratio lock ----------------------------------------------------------------------------

QPair<double, double> lock_partner(double moved, double ratio, double lo, double hi) {
  if (!(ratio > 0) || !std::isfinite(ratio)) return {std::clamp(moved, lo, hi), std::clamp(moved, lo, hi)};
  moved = std::clamp(moved, lo, hi);
  double partner = moved / ratio;
  if (partner < lo || partner > hi) {
    partner = std::clamp(partner, lo, hi);
    moved = std::clamp(partner * ratio, lo, hi);
  }
  return {moved, partner};
}

// ---- trait map -----------------------------------------------------------------------------

const TraitCell* TraitMap::cell(const QString& x, const QString& y) const {
  for (const TraitCell& c : cells) {
    if (c.x == x && c.y == y) return &c;
  }
  return nullptr;
}

int TraitMap::max_count() const {
  int m = 0;
  for (const TraitCell& c : cells) m = std::max(m, c.count);
  return m;
}

namespace {

QStringList strings(const QJsonValue& v) {
  QStringList out;
  for (const QJsonValue& s : v.toArray()) {
    if (s.isString()) out << s.toString();
  }
  return out;
}

}  // namespace

TraitMap parse_traitmap(const QJsonObject& reply) {
  TraitMap out;
  const QJsonObject x = reply.value(QStringLiteral("x")).toObject();
  const QJsonObject y = reply.value(QStringLiteral("y")).toObject();
  out.x_field = x.value(QStringLiteral("field")).toString();
  out.y_field = y.value(QStringLiteral("field")).toString();
  out.xs = strings(x.value(QStringLiteral("values")));
  out.ys = strings(y.value(QStringLiteral("values")));
  out.split_field = reply.value(QStringLiteral("split")).toObject().value(QStringLiteral("field")).toString();
  for (const QJsonValue& v : reply.value(QStringLiteral("cells")).toArray()) {
    const QJsonObject o = v.toObject();
    TraitCell c;
    c.x = o.value(QStringLiteral("x")).toString();
    c.y = o.value(QStringLiteral("y")).toString();
    c.count = o.value(QStringLiteral("count")).toInt();
    c.ids = strings(o.value(QStringLiteral("ids")));
    const QJsonObject split = o.value(QStringLiteral("split")).toObject();
    for (auto it = split.begin(); it != split.end(); ++it) c.split.append({it.key(), it.value().toInt()});
    if (c.count > 0) out.cells.push_back(c);
  }
  for (const QJsonValue& v : reply.value(QStringLiteral("empty")).toArray()) {
    const QJsonObject o = v.toObject();
    out.empty.push_back({o.value(QStringLiteral("x")).toString(), o.value(QStringLiteral("y")).toString()});
  }
  const QJsonObject unknown = reply.value(QStringLiteral("unknown")).toObject();
  out.unknown_count = unknown.value(QStringLiteral("count")).toInt();
  out.unknown_ids = strings(unknown.value(QStringLiteral("ids")));
  return out;
}

QStringList traitmap_fields(const TraitMap* last) {
  QStringList out{QStringLiteral("height_class"), QStringLiteral("build"), QStringLiteral("bust")};
  if (last) {
    for (const QString& f : {last->x_field, last->y_field, last->split_field}) {
      if (!f.isEmpty() && !out.contains(f)) out << f;
    }
  }
  return out;
}

}  // namespace rp::dashboard::figure_lab
