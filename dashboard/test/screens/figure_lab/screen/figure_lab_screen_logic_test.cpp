// Figure Lab screen: the request paths, reply reading, body builders, ratio lock and trait map
// parsing. No widgets, no network. Synthetic ids only ("testa", "probe_b").

#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QSet>

#include <cmath>
#include <iostream>

#include "screens/figure_lab/screen/figure_lab_api.hpp"

using namespace rp::dashboard::figure_lab;
using rp::dashboard::ApiResponse;

namespace {

int g_failures = 0;
void check(bool ok, const char* what, int line) {
  if (ok) return;
  std::cerr << "FAIL [line " << line << "]: " << what << "\n";
  ++g_failures;
}
#define CHECK(cond) check((cond), #cond, __LINE__)

bool near(double a, double b, double eps = 1e-9) { return std::fabs(a - b) <= eps; }

ApiResponse response(int status, const QByteArray& body) {
  ApiResponse r;
  r.status = status;
  r.ok = status >= 200 && status < 300;
  r.raw_body = body;
  if (status == 0) r.transport_error = QStringLiteral("Connection refused");
  return r;
}

bool keys_within(const QJsonObject& o, const QSet<QString>& allowed) {
  for (auto it = o.begin(); it != o.end(); ++it) {
    if (!allowed.contains(it.key())) {
      std::cerr << "  unexpected key " << it.key().toStdString() << "\n";
      return false;
    }
  }
  return true;
}

void test_replies() {
  const LabReply ok = read_lab_reply(response(200, R"({"subjects": []})"), "Subjects");
  CHECK(ok.ok && ok.json.contains("subjects") && ok.error.isEmpty());
  const LabReply created = read_lab_reply(response(201, R"({"proposal": "x"})"), "Saving");
  CHECK(created.ok);
  const LabReply refused = read_lab_reply(response(400, R"({"error": "id must be a character id"})"), "Saving");
  CHECK(!refused.ok && refused.error.contains("id must be a character id") && refused.error.contains("400"));
  const LabReply old = read_lab_reply(response(404, "<html>nope</html>"), "Subjects");
  CHECK(!old.ok && old.error.contains("too old"));
  const LabReply down = read_lab_reply(response(0, {}), "Subjects");
  CHECK(!down.ok && down.error.contains("did not answer") && down.error.contains("Connection refused"));
}

void test_paths() {
  CHECK(subjects_path() == "/figure-lab/subjects");
  CHECK(traitmap_path("height_class", "build", "") == "/figure-lab/traitmap?x=height_class&y=build");
  CHECK(traitmap_path("height_class", "build", "bust") ==
        "/figure-lab/traitmap?x=height_class&y=build&split=bust");
  CHECK(landmarks_get_path("testa", "concept:base:0:front") ==
        "/figure-lab/landmarks?id=testa&asset=concept%3Abase%3A0%3Afront");
  CHECK(art_request_path("/cast/art?id=testa&index=0", false) == "/cast/art?id=testa&index=0");
  CHECK(art_request_path("/cast/art?id=testa&index=0", true) == "/cast/art?id=testa&index=0&safe=1");
}

void test_subjects() {
  const QByteArray body = R"({"subjects": [
    {"id": "testa", "name": "Test A", "category": "staff",
     "head_heights": 7.5,
     "targets": {"height_cm": 170, "height_class": "average", "build": "athletic", "bust": "medium"},
     "concepts": [{"form": "base", "lock": 0, "art_url": "/cast/art?id=testa&index=0",
                   "sha256": "ABCDEF0123456789abcdef0123456789abcdef0123456789abcdef0123456789"},
                  {"form": "base", "lock": 1, "art_url": "/cast/art?id=testa&index=1", "sha256": "nope"},
                  {"form": "base", "lock": 2, "art_url": "/cast/art?id=testa&index=2", "sha256": null}],
     "models": [{"maker": "kimi", "file": "testa_kimi.glb",
                 "url": "/figure-lab/model?id=testa&maker=kimi&file=testa_kimi.glb", "bytes": 2048}]},
    {"id": "probe_b", "name": "Probe B", "category": "elite",
     "targets": {"height_cm": null, "height_class": null, "build": null, "bust": null},
     "concepts": [], "models": []}]})";
  const auto subjects = parse_subjects(QJsonDocument::fromJson(body).object());
  CHECK(subjects.size() == 2);
  if (subjects.size() != 2) return;
  const Subject& a = subjects[0];
  CHECK(a.id == "testa" && a.targets.height_cm && near(*a.targets.height_cm, 170));
  CHECK(a.head_heights && near(*a.head_heights, 7.5));
  CHECK(a.targets.bust_grade == "medium" && a.targets.build == "athletic");
  CHECK(a.concepts.size() == 3 && a.models.size() == 1 && a.models[0].bytes == 2048);
  // The lock's sha256 is kept (lower-cased) only when it is a sha256.
  CHECK(a.concepts[0].sha256 == "abcdef0123456789abcdef0123456789abcdef0123456789abcdef0123456789");
  CHECK(a.concepts.size() == 3 && a.concepts[1].sha256.isEmpty() && a.concepts[2].sha256.isEmpty());
  CHECK(height_text(a.targets) == "170 cm");
  CHECK(grades_text(a.targets) == "average, athletic, bust medium");
  const Subject& b = subjects[1];
  CHECK(!b.targets.height_cm && b.targets.bust_grade.empty());
  CHECK(height_text(b.targets) == "-" && grades_text(b.targets) == "-, -, bust -");
  // Asset keys follow the store's patterns.
  CHECK(concept_asset_key(a.concepts[0], false) == "concept:base:0:front");
  CHECK(concept_asset_key(a.concepts[0], true) == "concept:base:0:side");
  ConceptRef bad = a.concepts[0];
  bad.form = "Bad Form";
  CHECK(concept_asset_key(bad, false).isEmpty());
  CHECK(model_asset_key(a.models[0]) == "model:kimi:testa_kimi.glb");
  ModelRef bad_model = a.models[0];
  bad_model.file = "../x.glb";
  CHECK(model_asset_key(bad_model).isEmpty());
}

void test_lock() {
  // No clamping: the ratio holds exactly.
  auto [m1, p1] = lock_partner(0.90, 0.90, 0.85, 1.15);
  CHECK(near(m1, 0.90) && near(p1, 1.0));
  auto [m2, p2] = lock_partner(1.05, 0.95, 0.85, 1.15);
  CHECK(near(m2 / p2, 0.95, 1e-12));
  // The partner would leave the range: it stops at the edge and the moved one is pulled back.
  auto [m3, p3] = lock_partner(0.90, 0.75, 0.85, 1.15);
  CHECK(near(p3, 1.15) && near(m3, 1.15 * 0.75 < 0.85 ? 0.85 : 1.15 * 0.75));
  CHECK(m3 >= 0.85 && m3 <= 1.15 && p3 >= 0.85 && p3 <= 1.15);
  auto [m4, p4] = lock_partner(1.10, 1.10, 0.85, 1.15);
  CHECK(near(m4, 1.10) && near(p4, 1.0));
  auto [m5, p5] = lock_partner(0.9, 0.0, 0.85, 1.15);  // a broken ratio does not divide by zero
  CHECK(std::isfinite(m5) && std::isfinite(p5));
}

const QSet<QString> kReadingKeys{"width_cm", "depth_cm", "width_units", "depth_units", "confidence",
                                 "reasons", "scale_basis", "station_source"};

void test_reading_json() {
  Measurement m;
  m.band = Band::Waist;
  m.width_units = 212.3456;
  m.width_cm = 31.4;
  m.confidence = Confidence::Low;
  for (int i = 0; i < 20; ++i) m.reasons.push_back(std::string(400, 'r'));
  // No scale: cm go out as null even when the view computed one.
  const QJsonObject none = reading_json(m, ScaleBasis::None, true, false, false);
  CHECK(keys_within(none, kReadingKeys));
  CHECK(none.value("width_cm").isNull() && !none.contains("depth_cm"));
  CHECK(none.value("scale_basis").toString() == "none");
  CHECK(none.value("station_source").toString() == "proxy");
  CHECK(none.value("confidence").toString() == "low");
  CHECK(none.value("reasons").toArray().size() == 16);
  CHECK(none.value("reasons").toArray().at(0).toString().size() == 300);
  const QJsonObject scaled = reading_json(m, ScaleBasis::CardHeight, true, true, true);
  CHECK(near(scaled.value("width_cm").toDouble(), 31.4));
  CHECK(scaled.contains("depth_units") && scaled.value("depth_cm").isNull());
  CHECK(scaled.value("station_source").toString() == "marked");
  CHECK(near(scaled.value("width_units").toDouble(), 212.3456));
}

void test_bodies() {
  FigureProfile p;
  p.height_scale = 1.02;
  p.band(Band::Waist).width = 0.97;
  p.band(Band::Hips).width = 1.04;
  ViewReadings r;
  r.available = true;
  r.basis = "card_height";
  Measurement m;
  m.band = Band::Waist;
  m.width_units = 200;
  m.width_cm = 30;
  m.confidence = Confidence::Good;
  ScreenReading& waist = r.bands[static_cast<std::size_t>(Band::Waist)];
  waist.present = true;
  waist.before_json = reading_json(m, ScaleBasis::CardHeight, true, false, true);
  m.width_cm = 29.1;
  waist.after_json = reading_json(m, ScaleBasis::CardHeight, true, false, true);
  r.ratios_before.insert("waist_to_hips", 0.74);
  const QJsonObject body = proposal_body("testa", "concept:base:0:front", "softer hips", p, r);
  CHECK(keys_within(body, {"id", "asset", "note", "profile", "before", "after", "shot"}));
  CHECK(body.value("shot").toObject().value("camera_preset").toString() == "front");
  const QJsonObject profile = body.value("profile").toObject();
  CHECK(keys_within(profile, {"height_scale", "falloff", "band_at", "bands"}));
  CHECK(near(profile.value("height_scale").toDouble(), 1.02));
  CHECK(near(profile.value("bands").toObject().value("waist").toObject().value("width").toDouble(), 0.97));
  CHECK(profile.value("band_at").toObject().size() == 3);
  const QJsonObject before = body.value("before").toObject();
  CHECK(keys_within(before, {"bust", "waist", "hips", "ratios", "scale_basis"}));
  CHECK(!before.contains("bust") && before.contains("waist"));  // a band without a reading is left out
  CHECK(before.value("scale_basis").toString() == "card_height");
  CHECK(near(before.value("ratios").toObject().value("waist_to_hips").toDouble(), 0.74));
  CHECK(!body.value("after").toObject().contains("ratios"));
  CHECK(near(body.value("after").toObject().value("waist").toObject().value("width_cm").toDouble(), 29.1));

  const QJsonObject canvas{{"frame", QJsonObject{{"centre_x", 100}, {"floor_y", 380}, {"crown_y", 20}}},
                           {"bands", QJsonObject{{"bust", 0.72}, {"waist", 0.6}, {"hips", 0.5}}},
                           {"placed", QJsonArray{"crown", "floor"}},
                           {"edges", "not a contract field"}};
  const QString sha(64, QLatin1Char('a'));
  const QJsonObject lm = landmarks_body("testa", "concept:base:0:front", "front", canvas, QSize(200, 400), sha);
  CHECK(keys_within(lm, {"id", "asset", "view", "frame", "bands", "placed", "image_size", "sha256",
                         "tool_version", "root", "station_source", "confidence", "form", "pose"}));
  CHECK(lm.value("form").toString() == "base" && lm.value("pose").toString() == "front");
  CHECK(lm.value("view").toString() == "front" && lm.value("sha256").toString() == sha);
  CHECK(lm.value("image_size").toObject().value("width").toInt() == 200);
  const QJsonObject no_sha = landmarks_body("testa", "concept:base:0:front", "front", canvas, QSize(), "xyz");
  CHECK(!no_sha.contains("sha256") && !no_sha.contains("image_size"));

  LabReply stored;
  stored.ok = true;
  stored.status = 201;
  stored.json = QJsonObject{{"proposal", "20261216T000000Z-1"}, {"state", "draft"}};
  CHECK(proposal_reply_text(stored).contains("20261216T000000Z-1") && proposal_reply_text(stored).contains("draft"));
  LabReply refused;
  refused.error = "Saving the proposal: refused (HTTP 400)";
  CHECK(proposal_reply_text(refused) == refused.error);
}

// Codex F7: stored marks are applied only to the image they were placed on.
void test_stale_marks() {
  const QString sha(64, QLatin1Char('a'));
  const QString other(64, QLatin1Char('b'));
  const QJsonObject stored{{"frame", QJsonObject{{"centre_x", 100}, {"floor_y", 380}, {"crown_y", 20}}},
                           {"sha256", sha},
                           {"image_size", QJsonObject{{"width", 200}, {"height", 400}}}};
  CHECK(landmarks_mismatch(stored, sha, QSize(200, 400)).isEmpty());
  CHECK(landmarks_checked(stored));
  const QString by_sha = landmarks_mismatch(stored, other, QSize(200, 400));
  CHECK(by_sha.contains("sha256") && !by_sha.contains("size"));
  const QString by_size = landmarks_mismatch(stored, sha, QSize(100, 400));
  CHECK(by_size.contains("200x400") && by_size.contains("100x400") && !by_size.contains("sha256"));
  const QString both = landmarks_mismatch(stored, other, QSize(201, 400));
  CHECK(both.contains("sha256") && both.contains("size"));
  // Upper-case hex in the record is the same hash.
  QJsonObject upper = stored;
  upper.insert("sha256", sha.toUpper());
  CHECK(landmarks_mismatch(upper, sha, QSize(200, 400)).isEmpty());
  // Only the size is stored: it is still checked.
  QJsonObject size_only = stored;
  size_only.remove("sha256");
  CHECK(landmarks_checked(size_only));
  CHECK(landmarks_mismatch(size_only, other, QSize(200, 400)).isEmpty());
  CHECK(!landmarks_mismatch(size_only, other, QSize(200, 401)).isEmpty());
  // A record that names no image cannot be checked: it is allowed, and said to be unchecked.
  QJsonObject bare = stored;
  bare.remove("sha256");
  bare.remove("image_size");
  CHECK(!landmarks_checked(bare));
  CHECK(landmarks_mismatch(bare, sha, QSize(200, 400)).isEmpty());
}

void test_traitmap() {
  const QByteArray body = R"({
    "x": {"field": "height_class", "values": ["short", "tall"]},
    "y": {"field": "build", "values": ["slim", "athletic"]},
    "cells": [{"x": "short", "y": "slim", "count": 1, "ids": ["testa"], "split": {"medium": 1}},
              {"x": "tall", "y": "slim", "count": 2, "ids": ["probe_b", "testc"]}],
    "empty": [{"x": "short", "y": "athletic"}, {"x": "tall", "y": "athletic"}],
    "unknown": {"count": 1, "ids": ["teste"]},
    "split": {"field": "bust", "values": ["small", "medium"]}})";
  const TraitMap map = parse_traitmap(QJsonDocument::fromJson(body).object());
  CHECK(map.x_field == "height_class" && map.y_field == "build" && map.split_field == "bust");
  CHECK(map.xs == QStringList({"short", "tall"}) && map.ys == QStringList({"slim", "athletic"}));
  CHECK(map.cells.size() == 2 && map.empty.size() == 2 && map.max_count() == 2);
  CHECK(map.cell("tall", "slim") && map.cell("tall", "slim")->ids.size() == 2);
  CHECK(!map.cell("short", "athletic"));
  CHECK(map.cell("short", "slim")->split.size() == 1);
  CHECK(map.unknown_count == 1 && map.unknown_ids == QStringList({"teste"}));
  const QStringList fields = traitmap_fields(&map);
  CHECK(fields.contains("height_class") && fields.contains("build") && fields.contains("bust"));
  CHECK(traitmap_fields(nullptr).size() == 3);
}

}  // namespace

int main() {
  test_replies();
  test_paths();
  test_subjects();
  test_lock();
  test_reading_json();
  test_bodies();
  test_stale_marks();
  test_traitmap();
  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "figure_lab_screen_logic_tests: all checks passed\n";
  return 0;
}
