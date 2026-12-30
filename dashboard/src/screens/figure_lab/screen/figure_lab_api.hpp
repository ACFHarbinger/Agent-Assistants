#pragma once
// Figure Lab screen: what it asks the control server (/figure-lab/*, and /cast/art for concept
// images), how it reads the answers, and the bodies it sends. No widgets here.
//
// The /figure-lab routes answer with bare JSON: the object itself on success, and
// {"error": "<plain words>"} with a 4xx/5xx status on failure (README "Routes"). They have no
// {ok, contract, data} envelope, so the Cast screen's reader is not used.

#include <QByteArray>
#include <QJsonObject>
#include <QList>
#include <QPair>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVector>

#include <array>
#include <optional>

#include "net/api_client.hpp"
#include "screens/figure_lab/core/figure_profile.hpp"

namespace rp::dashboard::figure_lab {

// ---- replies -------------------------------------------------------------------------------

struct LabReply {
  int status = 0;     // 0: no HTTP answer
  bool ok = false;    // 2xx
  QJsonObject json;   // the parsed body when it is a JSON object
  QByteArray bytes;   // the raw body (images, GLB)
  QString error;      // plain words when !ok
};

// `what` names the request in the error text, e.g. "the subjects".
LabReply read_lab_reply(const ApiResponse& response, const QString& what);

// ---- paths ---------------------------------------------------------------------------------

QString subjects_path();
QString landmarks_get_path(const QString& id, const QString& asset);
QString landmarks_post_path();
QString proposals_path();
QString proposals_get_path(const QString& id);
// x and y default to height_class and build on the server; an empty split sends none.
QString traitmap_path(const QString& x, const QString& y, const QString& split);
// The concept's art_url as the subjects reply gives it, plus "&safe=1" when Safe Share is on
// (the same rule the Cast screen applies to /cast/art).
QString art_request_path(const QString& art_url, bool safe);

// ---- subjects ------------------------------------------------------------------------------

struct ConceptRef {
  QString form;     // "base" or a form id
  int lock = 0;     // index into the card's art.locks
  QString expression;
  QString art_url;  // "/cast/art?id=<id>&index=<n>"
  QString sha256;   // the lock's sha256 from the card (64 lower-case hex), or empty
};

struct ModelRef {
  QString maker;
  QString file;
  QString url;  // "/figure-lab/model?id=&maker=&file="
  qint64 bytes = 0;
};

struct FormRef {
  QString id;
  QString kind;
  QString label;
  CardTargets targets;
};

struct Subject {
  QString id;
  QString name;
  QString category;
  CardTargets targets;  // grades are the card's words; empty / nullopt for null or TBD
  std::optional<double> head_heights;
  QVector<ConceptRef> concepts;
  QVector<ModelRef> models;
  QVector<FormRef> forms;
  std::optional<double> lineup_height_cm;  // from the lineup table, when present
};

QVector<Subject> parse_subjects(const QJsonObject& reply);
// "170 cm" or "-" ; grades joined, e.g. "tall, athletic, bust medium".
QString height_text(const CardTargets& targets);
QString grades_text(const CardTargets& targets);

// ---- asset keys (README /figure-lab/landmarks) -------------------------------------------

// "concept:<form>:<lock>:<front|side>", or empty when the form does not fit the key pattern.
QString concept_asset_key(const ConceptRef& ref, bool side);
// "model:<maker>:<file>", or empty when maker or file does not fit.
QString model_asset_key(const ModelRef& model);

// ---- profile and readings ------------------------------------------------------------------

QJsonObject profile_json(const FigureProfile& profile);

// One band's reading as the screen shows it and as a proposal carries it.
struct ScreenReading {
  bool present = false;     // false: no reading (an edge handle missing, no model...)
  QString before_text;      // e.g. "31.4 cm (212 px)"
  QString after_text;       // the same through the profile
  QString confidence;       // "good", "low", "unreliable" (of the original reading)
  QStringList reasons;      // why the confidence is not good
  QString basis;            // "none", "card_height", "model_metres"
  QString target;           // the card's grade or "no target"
  QJsonObject before_json;  // the proposal's before.<band> (READING_KEYS only)
  QJsonObject after_json;   // the proposal's after.<band>
};

struct ViewReadings {
  bool available = false;  // the view has something to read (an image, a model)
  QString basis;           // block scale basis: "none", "card_height", "model_metres"
  std::array<ScreenReading, 3> bands{};
  QJsonObject ratios_before;  // e.g. {"waist_to_hips": 0.74}
  QJsonObject ratios_after;
  QString budget;  // "1 px = N mm ..." readout
};

// A reading row for the proposal from a Measurement. cm are sent as null when the basis is
// "none" (the server refuses cm without a scale). `width` and `depth` pick the units the view
// measured: front views send width, side views depth, the 3D view both.
QJsonObject reading_json(const Measurement& m, ScaleBasis basis, bool width, bool depth,
                         bool placed);

// The whole POST /figure-lab/proposals body: id, asset, note, profile, before, after.
QJsonObject proposal_body(const QString& id, const QString& asset, const QString& note,
                          const FigureProfile& profile, const ViewReadings& readings);

// The POST /figure-lab/landmarks body: the canvas's frame/bands/placed plus id, asset, view,
// the image size, its sha256 and the tool version (Codex F7: marks carry what they were
// placed on).
QJsonObject landmarks_body(const QString& id, const QString& asset, const QString& view,
                           const QJsonObject& canvas_json, const QSize& image_size,
                           const QString& sha256);

// Codex F7: a stored landmark set names the image it was placed on (sha256, image_size).
// Returns plain words saying why `stored` must not be applied to the image now shown (another
// sha256, or another size), or an empty string when it may be. A record that carries neither
// field cannot be checked and is allowed; landmarks_checked() tells the two apart.
QString landmarks_mismatch(const QJsonObject& stored, const QString& sha256, const QSize& image_size);
bool landmarks_checked(const QJsonObject& stored);

// "20261216T183000Z-1 (draft)" or the error.
QString proposal_reply_text(const LabReply& reply);

// ---- ratio lock (Gemini-1) -----------------------------------------------------------------

// Keeps moved / partner == ratio while `moved` changes, inside [lo, hi] for both. When the
// partner would leave the range it is clamped and `moved` is pulled back so the ratio still
// holds. Returns {moved, partner}.
QPair<double, double> lock_partner(double moved, double ratio, double lo, double hi);

// ---- trait map -----------------------------------------------------------------------------

struct TraitCell {
  QString x;
  QString y;
  int count = 0;
  QStringList ids;
  QList<QPair<QString, int>> split;  // split value -> count, sorted by value name
};

struct TraitMap {
  QString x_field;
  QString y_field;
  QString split_field;  // empty: no split
  QStringList xs;
  QStringList ys;
  QVector<TraitCell> cells;               // only non-empty cells
  QVector<QPair<QString, QString>> empty;  // (x, y) of cells with no character
  int unknown_count = 0;
  QStringList unknown_ids;

  const TraitCell* cell(const QString& x, const QString& y) const;
  int max_count() const;
};

TraitMap parse_traitmap(const QJsonObject& reply);
// Fields the pickers offer: the card schema's one-value stats the README names, plus any
// field the last reply used.
QStringList traitmap_fields(const TraitMap* last);

}  // namespace rp::dashboard::figure_lab
