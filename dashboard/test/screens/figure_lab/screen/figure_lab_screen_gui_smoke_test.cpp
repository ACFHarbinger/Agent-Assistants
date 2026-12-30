// Offscreen smoke test of the Figure Lab screen. A fake transport answers every request with a
// synthetic reply and records what was asked; nothing leaves the process, settings go to a
// temporary file. Subjects, the PNG and the GLB are made up here ("testa", "probe_b"; the
// mannequin from the view3d tests). Saves two screenshots to
// ~/RoguePlay-Data/screenshots/figure-lab/ (or --screenshots-dir <dir>).

#include <QApplication>
#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QDir>
#include <QElapsedTimer>
#include <QFile>
#include <QHash>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMouseEvent>
#include <QPainter>
#include <QPushButton>
#include <QSet>
#include <QSlider>
#include <QTableWidget>
#include <QTabWidget>
#include <QTemporaryDir>
#include <QTreeWidget>
#include <QUrlQuery>

#include <clocale>
#include <cmath>
#include <iostream>
#include <memory>
#include <utility>
#include <vector>

#include "screens/figure_lab/screen/figure_lab_panes.hpp"
#include "screens/figure_lab/screen/figure_lab_screen.hpp"
#include "screens/figure_lab/screen/figure_lab_traitmap.hpp"
#include "screens/figure_lab/screen/register.hpp"
#include "screens/figure_lab/screen/sketch_check_panel.hpp"
#include "screens/figure_lab/view3d/synthetic_figure.hpp"
#include "support/isolated_settings.hpp"
#include "ui/frame/layout_store.hpp"

using namespace rp::dashboard::figure_lab;
using rp::dashboard::ApiCallback;
using rp::dashboard::ApiRequest;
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

bool same_profile(const FigureProfile& a, const FigureProfile& b) {
  if (!near(a.height_scale, b.height_scale) || !near(a.falloff, b.falloff)) return false;
  for (std::size_t i = 0; i < 3; ++i) {
    if (!near(a.band_at[i], b.band_at[i]) || !near(a.bands[i].width, b.bands[i].width) ||
        !near(a.bands[i].depth, b.bands[i].depth)) {
      return false;
    }
  }
  return true;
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

ApiResponse reply(int status, const QByteArray& body) {
  ApiResponse out;
  out.status = status;
  out.ok = status >= 200 && status < 300;
  out.raw_body = body;
  return out;
}

QByteArray json(const QJsonObject& o) { return QJsonDocument(o).toJson(QJsonDocument::Compact); }

QByteArray png_bytes(const QImage& image) {
  QByteArray out;
  QBuffer buffer(&out);
  buffer.open(QIODevice::WriteOnly);
  image.save(&buffer, "PNG");
  return out;
}

QString sha256_hex(const QByteArray& bytes) {
  return QString::fromLatin1(QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex());
}

// What /cast/art sends in place of art that is not T0 when Safe Share is on: same size here,
// so only the sha256 tells it from the art.
QByteArray mask_png() {
  QImage image(200, 400, QImage::Format_ARGB32);
  image.fill(QColor(0x40, 0x40, 0x48));
  return png_bytes(image);
}

// A front figure on a transparent background: head, torso narrowing at the waist, legs.
// `changed` adds a mark, as if the file had been edited after its lock.
QByteArray figure_png(bool changed = false) {
  QImage image(200, 400, QImage::Format_ARGB32);
  image.fill(Qt::transparent);
  QPainter p(&image);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(0x8a, 0x6f, 0x5a));
  p.drawEllipse(QPointF(100, 45), 22, 28);                   // head
  p.drawRect(QRectF(92, 70, 16, 14));                         // neck
  p.drawPolygon(QPolygonF({QPointF(62, 86), QPointF(138, 86),  // shoulders to waist to hips
                           QPointF(128, 150), QPointF(118, 190), QPointF(134, 230),
                           QPointF(66, 230), QPointF(82, 190), QPointF(72, 150)}));
  p.drawRect(QRectF(72, 228, 24, 150));                       // legs
  p.drawRect(QRectF(104, 228, 24, 150));
  if (changed) p.drawRect(QRectF(4, 4, 6, 6));
  p.end();
  return png_bytes(image);
}

QByteArray subjects_json(const QString& lock_sha, bool with_testa) {
  const QJsonObject testa{
      {"id", "testa"},
      {"name", "Test A"},
      {"category", "staff"},
      {"targets", QJsonObject{{"height_cm", 170}, {"height_class", "average"}, {"build", "athletic"},
                              {"bust", "medium"}}},
      {"concepts", QJsonArray{QJsonObject{{"form", "base"}, {"lock", 0}, {"expression", QJsonValue()},
                                          {"sha256", lock_sha},
                                          {"art_url", "/cast/art?id=testa&index=0"}}}},
      {"forms", QJsonArray{}},
      {"models", QJsonArray{QJsonObject{{"maker", "kimi"},
                                        {"file", "testa_kimi.glb"},
                                        {"url", "/figure-lab/model?id=testa&maker=kimi&file=testa_kimi.glb"},
                                        {"bytes", 123456}}}}};
  const QJsonObject probe{
      {"id", "probe_b"},
      {"name", "Probe B"},
      {"category", "elite"},
      {"targets", QJsonObject{{"height_cm", QJsonValue()}, {"height_class", QJsonValue()},
                              {"build", QJsonValue()}, {"bust", QJsonValue()}}},
      {"concepts", QJsonArray{}},
      {"forms", QJsonArray{}},
      {"models", QJsonArray{}}};
  // A model and no concept: the 3D view takes its band heights from the model's stored marks.
  const QJsonObject probe_c{
      {"id", "probe_c"},
      {"name", "Probe C"},
      {"category", "staff"},
      {"targets", QJsonObject{{"height_cm", 165}, {"height_class", "average"}, {"build", "slim"},
                              {"bust", QJsonValue()}}},
      {"concepts", QJsonArray{}},
      {"forms", QJsonArray{}},
      {"models", QJsonArray{QJsonObject{{"maker", "kimi"},
                                        {"file", "probe_c_kimi.glb"},
                                        {"url", "/figure-lab/model?id=probe_c&maker=kimi&file=probe_c_kimi.glb"},
                                        {"bytes", 654321}}}}};
  QJsonArray all;
  if (with_testa) all.append(testa);
  all.append(probe);
  all.append(probe_c);
  return json(QJsonObject{{"subjects", all}});
}

// The model's stored marks: waist and hips placed, bust left at its default height.
QJsonObject probe_c_model_marks() {
  return QJsonObject{{"id", "probe_c"},
                     {"asset", "model:kimi:probe_c_kimi.glb"},
                     {"view", "front"},
                     {"bands", QJsonObject{{"bust", 0.72}, {"waist", 0.60}, {"hips", 0.50}}},
                     {"placed", QJsonArray{"waist", "hips"}},
                     {"updated", "2026-12-16T00:00:00Z"}};
}

QByteArray traitmap_json(const QString& split) {
  QJsonObject out{
      {"x", QJsonObject{{"field", "height_class"}, {"values", QJsonArray{"short", "average", "tall"}}}},
      {"y", QJsonObject{{"field", "build"}, {"values", QJsonArray{"slim", "athletic"}}}},
      {"cells", QJsonArray{
          QJsonObject{{"x", "short"}, {"y", "slim"}, {"count", 1}, {"ids", QJsonArray{"testc"}}},
          QJsonObject{{"x", "average"}, {"y", "athletic"}, {"count", 1}, {"ids", QJsonArray{"testa"}}},
          QJsonObject{{"x", "tall"}, {"y", "slim"}, {"count", 3},
                      {"ids", QJsonArray{"probe_b", "testd", "testf"}}},
          QJsonObject{{"x", "tall"}, {"y", "athletic"}, {"count", 2}, {"ids", QJsonArray{"testg", "testh"}}},
          QJsonObject{{"x", "average"}, {"y", "slim"}, {"count", 2}, {"ids", QJsonArray{"testi", "testj"}}}}},
      {"empty", QJsonArray{QJsonObject{{"x", "short"}, {"y", "athletic"}}}},
      {"unknown", QJsonObject{{"count", 1}, {"ids", QJsonArray{"teste"}}}}};
  if (!split.isEmpty()) out.insert("split", QJsonObject{{"field", split}, {"values", QJsonArray{"medium"}}});
  return json(out);
}

struct FakeServer {
  std::vector<ApiRequest> asked;
  QByteArray png = figure_png();
  QByteArray changed_png = figure_png(true);
  QByteArray mask = mask_png();
  QByteArray glb;
  // "<id>|<asset>" -> the stored body. POST stores; GET answers it, else 404.
  QHash<QString, QJsonObject> stored_landmarks;
  bool with_testa = true;       // false: a reload whose cards no longer hold testa
  bool art_changed = false;     // the file no longer matches the card's lock
  bool safe_serves_art = false; // Safe Share on, but the art is T0: the art itself is sent
  // Requests whose path starts with one of these wait until release(): a slow server.
  QStringList defer;
  std::vector<std::pair<ApiRequest, ApiCallback>> waiting;

  FakeServer() {
    const auto bytes = figlab_test::make_glb(figlab_test::mannequin(1.7));
    glb = QByteArray(reinterpret_cast<const char*>(bytes.data()), static_cast<qsizetype>(bytes.size()));
    stored_landmarks.insert("probe_c|model:kimi:probe_c_kimi.glb", probe_c_model_marks());
  }

  void answer(const ApiRequest& request, const ApiCallback& done) {
    for (const QString& prefix : defer) {
      if (request.path.startsWith(prefix)) {
        waiting.emplace_back(request, done);
        return;
      }
    }
    respond(request, done);
  }

  void release() {
    auto now = std::move(waiting);
    waiting.clear();
    for (auto& [request, done] : now) respond(request, done);
  }

  void respond(const ApiRequest& request, const ApiCallback& done) {
    asked.push_back(request);
    const QString path = request.path;
    if (request.verb == "GET" && path == "/figure-lab/subjects") {
      done(reply(200, subjects_json(sha256_hex(png), with_testa)));
    } else if (request.verb == "GET" && path.startsWith("/cast/art?id=testa&index=0")) {
      const bool safe = path.contains("safe=1");
      done(reply(200, safe && !safe_serves_art ? mask : (art_changed ? changed_png : png)));
    } else if (request.verb == "GET" && (path == "/figure-lab/model?id=testa&maker=kimi&file=testa_kimi.glb" ||
                                         path == "/figure-lab/model?id=probe_c&maker=kimi&file=probe_c_kimi.glb")) {
      done(reply(200, glb));
    } else if (request.verb == "GET" && path.startsWith("/figure-lab/landmarks?")) {
      const QUrlQuery q(path.mid(path.indexOf('?') + 1));
      const QString key = q.queryItemValue("id", QUrl::FullyDecoded) + "|" +
                          q.queryItemValue("asset", QUrl::FullyDecoded);
      if (stored_landmarks.contains(key)) {
        done(reply(200, json(stored_landmarks.value(key))));
      } else {
        done(reply(404, R"({"error": "no landmarks are stored for that asset"})"));
      }
    } else if (request.verb == "POST" && path == "/figure-lab/landmarks") {
      QJsonObject body = QJsonDocument::fromJson(request.body).object();
      body.insert("updated", "2026-12-16T00:00:00Z");
      stored_landmarks.insert(body.value("id").toString() + "|" + body.value("asset").toString(), body);
      done(reply(200, json(body)));
    } else if (request.verb == "POST" && path == "/figure-lab/proposals") {
      QJsonObject body = QJsonDocument::fromJson(request.body).object();
      body.insert("proposal", "20261216T000000Z-1");
      body.insert("state", "draft");
      body.insert("created", "2026-12-16T00:00:00Z");
      done(reply(201, json(body)));
    } else if (request.verb == "GET" && path.startsWith("/figure-lab/traitmap?")) {
      done(reply(200, traitmap_json(path.contains("split=bust") ? QStringLiteral("bust") : QString())));
    } else {
      done(reply(404, R"({"error": "unknown route"})"));
    }
  }

  int count(const QByteArray& verb, const QString& prefix) const {
    int n = 0;
    for (const auto& r : asked) n += (r.verb == verb && r.path.startsWith(prefix)) ? 1 : 0;
    return n;
  }

  QJsonObject last_body(const QString& path) const {
    for (auto it = asked.rbegin(); it != asked.rend(); ++it) {
      if (it->path == path) return QJsonDocument::fromJson(it->body).object();
    }
    return {};
  }

  QString last_path(const QString& prefix) const {
    for (auto it = asked.rbegin(); it != asked.rend(); ++it) {
      if (it->path.startsWith(prefix)) return it->path;
    }
    return {};
  }
};

void settle(int ms = 80) {
  QElapsedTimer t;
  t.start();
  while (t.elapsed() < ms) QApplication::processEvents(QEventLoop::AllEvents, 10);
}

const QSet<QString> kReadingKeys{"width_cm", "depth_cm", "width_units", "depth_units", "confidence",
                                 "reasons", "scale_basis", "station_source"};

void check_readings_block(const QJsonObject& block, int line) {
  check(keys_within(block, {"bust", "waist", "hips", "ratios", "scale_basis"}), "readings block keys", line);
  const QString basis = block.value("scale_basis").toString();
  check(basis == "none" || basis == "card_height" || basis == "model_metres", "block scale_basis", line);
  for (const char* band : {"bust", "waist", "hips"}) {
    if (!block.contains(band)) continue;
    const QJsonObject r = block.value(band).toObject();
    check(keys_within(r, kReadingKeys), "reading keys", line);
    const bool none = basis == "none" || r.value("scale_basis").toString() == "none";
    if (none) {
      check(r.value("width_cm").isNull() || r.value("width_cm").isUndefined(), "no cm without a basis", line);
      check(r.value("depth_cm").isNull() || r.value("depth_cm").isUndefined(), "no cm without a basis", line);
    }
  }
}

QString g_dump_dir;  // --dump-dir: the POST bodies, for the server's own validator

void dump(const QString& name, const QJsonObject& body) {
  if (g_dump_dir.isEmpty()) return;
  QDir().mkpath(g_dump_dir);
  QFile f(QDir(g_dump_dir).filePath(name));
  if (f.open(QIODevice::WriteOnly)) f.write(QJsonDocument(body).toJson());
}

bool save_shot(QWidget& w, const QString& dir, const QString& name) {
  QDir().mkpath(dir);
  const QString path = QDir(dir).filePath(name);
  const QImage shot = w.grab().toImage();
  const bool ok = shot.save(path, "PNG");
  std::cout << (ok ? "saved " : "could not save ") << path.toStdString() << " (" << shot.width() << "x"
            << shot.height() << ")\n";
  return ok;
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);
  std::setlocale(LC_NUMERIC, "C");
  QString shots = QDir::homePath() + QStringLiteral("/RoguePlay-Data/screenshots/figure-lab");
  for (int i = 1; i + 1 < argc; ++i) {
    if (std::string(argv[i]) == "--screenshots-dir") shots = QString::fromLocal8Bit(argv[i + 1]);
    if (std::string(argv[i]) == "--dump-dir") g_dump_dir = QString::fromLocal8Bit(argv[i + 1]);
  }

  // The registered screen.
  {
    auto screen = create_figure_lab_screen(nullptr);
    CHECK(screen->descriptor().id == "figure_lab" && screen->descriptor().label == "Figure Lab");
    CHECK(screen->descriptor().group == "Command & Telemetry");
    CHECK(!screen->commands().empty());
    delete screen->widget();
  }

  // ---- a navigation that arrives before the first subjects reply: the id waits for the list ----
  {
    FakeServer slow;
    slow.defer << "/figure-lab/subjects";
    FigureLabScreen screen;
    std::unique_ptr<QWidget> owner(screen.widget());
    FigureLabWidget* w = screen.lab_widget();
    w->set_transport([&slow](const ApiRequest& r, ApiCallback done) { slow.answer(r, done); });
    screen.on_activated(rp::dashboard::NavigationRequest{"figure_lab", {{"id", "probe_b"}}});
    CHECK(!w->subjects_loaded() && w->current_id().isEmpty());
    CHECK(w->pending_subject() == "probe_b");
    CHECK(slow.waiting.size() == 1);
    slow.release();
    CHECK(w->subjects_loaded());
    CHECK(w->current_id() == "probe_b");
    CHECK(w->selected_ids() == QStringList({"probe_b"}));
    CHECK(w->pending_subject().isEmpty());
    // Once the list is filled, a navigation selects at once.
    screen.on_activated(rp::dashboard::NavigationRequest{"figure_lab", {{"id", "probe_c"}}});
    CHECK(w->current_id() == "probe_c" && w->pending_subject().isEmpty());
  }

  FakeServer server;
  FigureLabWidget lab;
  lab.set_transport([&server](const ApiRequest& r, ApiCallback done) { server.answer(r, done); });
  lab.resize(1700, 1000);
  lab.show();
  settle();

  // ---- subjects ----
  lab.reload();
  CHECK(server.count("GET", "/figure-lab/subjects") == 1);
  CHECK(lab.subject_list()->topLevelItemCount() == 3);
  CHECK(lab.subject_list()->topLevelItem(0)->text(2) == "170 cm");
  CHECK(!lab.showing_canvas() && !lab.showing_model());

  // ---- a subject with a concept and a model ----
  CHECK(lab.select_subject("testa"));
  settle();
  CHECK(lab.current_id() == "testa");
  CHECK(server.count("GET", "/cast/art?id=testa&index=0") == 1);
  CHECK(server.count("GET", "/figure-lab/model?") == 1);
  CHECK(server.count("GET", "/figure-lab/landmarks?id=testa&asset=concept%3Abase%3A0%3Afront") == 1);
  CHECK(server.count("GET", "/figure-lab/landmarks?id=testa&asset=model%3Akimi%3Atesta_kimi.glb") == 1);
  CHECK(lab.pane2d()->hasImage() && lab.showing_canvas());
  CHECK(lab.pane3d()->hasModel() && lab.showing_model());
  CHECK(lab.concept_asset() == "concept:base:0:front");
  CHECK(lab.model_asset() == "model:kimi:testa_kimi.glb");
  CHECK(server.count("POST", "/figure-lab/landmarks") == 0);  // defaults are not posted

  // ---- sliders: both views get the same profile ----
  QSlider* waist = lab.band_slider(Band::Waist, false);
  QSlider* hips = lab.band_slider(Band::Hips, false);
  lab.begin_edit();  // slider press
  CHECK(lab.pane2d()->editing() && lab.pane3d()->editing());
  waist->setValue(900);
  CHECK(near(lab.pane2d()->profile().band(Band::Waist).width, 0.9));
  CHECK(near(lab.pane3d()->profile().band(Band::Waist).width, 0.9));
  CHECK(same_profile(lab.pane2d()->profile(), lab.pane3d()->profile()));
  lab.end_edit();  // slider release
  CHECK(!lab.pane2d()->editing() && !lab.pane3d()->editing());
  lab.height_slider()->setValue(1050);
  lab.band_slider(Band::Bust, true)->setValue(1100);
  CHECK(near(lab.pane2d()->profile().height_scale, 1.05) && near(lab.pane3d()->profile().height_scale, 1.05));
  CHECK(near(lab.pane3d()->profile().band(Band::Bust).depth, 1.1));
  CHECK(same_profile(lab.pane2d()->profile(), lab.pane3d()->profile()));
  CHECK(same_profile(lab.shared_profile(), lab.pane3d()->profile()));

  // ---- ratio lock: waist : hip width stays 0.9 ----
  lab.set_ratio_lock(true);
  hips->setValue(1100);
  CHECK(waist->value() == 990);
  CHECK(near(lab.pane3d()->profile().band(Band::Waist).width / lab.pane3d()->profile().band(Band::Hips).width, 0.9));
  waist->setValue(870);  // hips would be 966.7 -> 967
  CHECK(std::abs(hips->value() - 967) <= 1);
  CHECK(same_profile(lab.pane2d()->profile(), lab.pane3d()->profile()));
  lab.set_ratio_lock(false);
  waist->setValue(950);
  CHECK(std::abs(hips->value() - 967) <= 1);  // unlocked: hips stay

  // ---- a proposal before crown and floor are placed: no scale, so no cm ----
  CHECK(lab.pane2d()->autoFitEdges() >= 2);
  CHECK(!lab.landmarks_pending());  // edges are not landmarks: nothing to post
  lab.save_button()->click();
  CHECK(server.count("POST", "/figure-lab/proposals") == 1);
  const QJsonObject unscaled = server.last_body("/figure-lab/proposals");
  dump("proposal_2d_none.json", unscaled);
  CHECK(unscaled.value("before").toObject().value("scale_basis").toString() == "none");
  CHECK(unscaled.value("before").toObject().value("waist").toObject().value("width_cm").isNull());
  CHECK(unscaled.value("before").toObject().value("waist").toObject().value("width_units").toDouble() > 0);
  check_readings_block(unscaled.value("before").toObject(), __LINE__);

  // ---- landmarks: an edit is posted (debounced) and its band heights reach the 3D view ----
  const QJsonObject placed{
      {"frame", QJsonObject{{"centre_x", 100}, {"floor_y", 378}, {"crown_y", 17}}},
      {"bands", QJsonObject{{"bust", 0.74}, {"waist", 0.58}, {"hips", 0.48}}},
      {"placed", QJsonArray{"crown", "floor", "centre", "waist", "hips"}}};
  QString error;
  CHECK(lab.pane2d()->setLandmarksJson(placed, &error));
  CHECK(lab.landmarks_pending());
  CHECK(server.count("POST", "/figure-lab/landmarks") == 0);
  lab.flush_landmarks();
  CHECK(server.count("POST", "/figure-lab/landmarks") == 1);
  const QJsonObject lm = server.last_body("/figure-lab/landmarks");
  dump("landmarks.json", lm);
  CHECK(lm.value("id").toString() == "testa" && lm.value("asset").toString() == "concept:base:0:front");
  CHECK(lm.value("view").toString() == "front");
  CHECK(lm.value("frame").toObject().value("floor_y").toDouble() > lm.value("frame").toObject().value("crown_y").toDouble());
  CHECK(lm.value("placed").toArray().contains(QJsonValue("waist")));
  CHECK(lm.value("image_size").toObject().value("width").toInt() == 200);
  CHECK(lm.value("sha256").toString().size() == 64);
  CHECK(near(lab.pane3d()->profile().band_at[static_cast<std::size_t>(Band::Waist)], 0.58, 1e-6));
  CHECK(same_profile(lab.pane2d()->profile(), lab.pane3d()->profile()));
  lab.flush_landmarks();  // nothing new: no second post
  CHECK(server.count("POST", "/figure-lab/landmarks") == 1);

  // Edges from the alpha outline, so the 2D view has readings.
  CHECK(lab.pane2d()->autoFitEdges() >= 2);
  lab.pane3d()->flush();
  lab.refresh_readings();
  const ViewReadings r2 = lab.pane2d()->readings();
  const ViewReadings r3 = lab.pane3d()->readings();
  CHECK(r2.available && r3.available);
  CHECK(r2.basis == "card_height");  // crown + floor placed and the card has 170 cm
  CHECK(r3.basis == "model_metres" || r3.basis == "card_height");
  CHECK(r2.bands[static_cast<std::size_t>(Band::Waist)].present);
  CHECK(r3.bands[static_cast<std::size_t>(Band::Waist)].present);
  CHECK(r2.bands[static_cast<std::size_t>(Band::Waist)].target == "no target");
  CHECK(r2.bands[static_cast<std::size_t>(Band::Bust)].target == "medium");
  CHECK(r2.budget.startsWith("1 px = "));
  CHECK(lab.readings_table()->rowCount() == 3);
  CHECK(lab.readings_table()->item(1, 0)->text() == "waist");
  CHECK(lab.readings_table()->item(1, 5)->text() == "no target");
  CHECK(lab.readings_table()->item(0, 5)->text() == "medium");
  CHECK(lab.readings_table()->item(1, 2)->text() != "no model");
  CHECK(lab.budget_label()->text().contains("1 px = "));

  // ---- save as proposal (2D readings), then from the 3D view ----
  lab.note_edit()->setText("softer hips, synthetic test");
  lab.save_button()->click();
  CHECK(server.count("POST", "/figure-lab/proposals") == 2);
  QJsonObject prop = server.last_body("/figure-lab/proposals");
  dump("proposal_2d.json", prop);
  CHECK(keys_within(prop, {"id", "asset", "note", "profile", "before", "after", "shot"}));
  CHECK(lab.honest_label() && lab.honest_label()->text().contains("Honest numbers") == false);
  CHECK(!lab.honest_label()->text().contains(QStringLiteral("7.5")));
  CHECK(!lab.honest_label()->text().contains(QStringLiteral("0.10")));
  CHECK(lab.honest_label()->text().contains(QStringLiteral("flip test")));
  CHECK(lab.evidence_label() != nullptr);
  CHECK(prop.value("id").toString() == "testa" && prop.value("asset").toString() == "concept:base:0:front");
  CHECK(prop.value("note").toString() == "softer hips, synthetic test");
  const QJsonObject prof = prop.value("profile").toObject();
  CHECK(near(prof.value("height_scale").toDouble(), 1.05));
  CHECK(near(prof.value("bands").toObject().value("waist").toObject().value("width").toDouble(), 0.95));
  CHECK(near(prof.value("band_at").toObject().value("waist").toDouble(), 0.58, 1e-4));
  check_readings_block(prop.value("before").toObject(), __LINE__);
  check_readings_block(prop.value("after").toObject(), __LINE__);
  CHECK(prop.value("before").toObject().contains("waist"));
  CHECK(prop.value("before").toObject().value("waist").toObject().contains("width_units"));
  CHECK(lab.reply_label()->text().contains("20261216T000000Z-1") && lab.reply_label()->text().contains("draft"));
  lab.set_proposal_source(1);
  lab.save_button()->click();
  CHECK(server.count("POST", "/figure-lab/proposals") == 3);
  prop = server.last_body("/figure-lab/proposals");
  dump("proposal_3d.json", prop);
  CHECK(prop.value("asset").toString() == "model:kimi:testa_kimi.glb");
  check_readings_block(prop.value("before").toObject(), __LINE__);
  CHECK(prop.value("before").toObject().value("waist").toObject().contains("depth_units"));
  lab.set_proposal_source(0);

  // Screenshot of the studio with a profile applied.
  lab.pane2d()->setGhost(true, 0.35);
  lab.pane3d()->flush();
  settle(200);
  CHECK(save_shot(lab, shots, "screen-smoke.png"));

  // ---- side view: its own landmark set ----
  lab.set_side(true);
  CHECK(lab.concept_asset() == "concept:base:0:side");
  CHECK(lab.pane2d()->side());
  CHECK(server.count("GET", "/figure-lab/landmarks?id=testa&asset=concept%3Abase%3A0%3Aside") == 1);
  lab.set_side(false);

  constexpr auto kWaist = static_cast<std::size_t>(Band::Waist);
  constexpr auto kHips = static_cast<std::size_t>(Band::Hips);
  constexpr auto kBust = static_cast<std::size_t>(Band::Bust);
  auto canvas_placed = [&lab]() { return lab.pane2d()->landmarksJson().value("placed").toArray(); };
  auto canvas_band = [&lab](const char* band) {
    return lab.pane2d()->landmarksJson().value("bands").toObject().value(band).toDouble();
  };
  auto reselect_testa = [&lab]() { return lab.select_subject("probe_b") && lab.select_subject("testa"); };

  // ---- stored concept marks come back when the subject is loaded again ----
  const QString front_key = "testa|concept:base:0:front";
  CHECK(server.stored_landmarks.contains(front_key));
  const int posts_before_reload = server.count("POST", "/figure-lab/landmarks");
  CHECK(reselect_testa());
  CHECK(canvas_placed().contains(QJsonValue("waist")) && canvas_placed().contains(QJsonValue("crown")));
  CHECK(near(canvas_band("waist"), 0.58, 1e-4));
  CHECK(near(lab.pane3d()->profile().band_at[kWaist], 0.58, 1e-4));
  CHECK(lab.status_label()->text().contains("Loaded the landmarks of concept:base:0:front"));
  lab.flush_landmarks();
  CHECK(server.count("POST", "/figure-lab/landmarks") == posts_before_reload);  // loading is no edit

  // ---- marks stored for another image are not applied (Codex F7) ----
  const QJsonObject good_marks = server.stored_landmarks.value(front_key);
  QJsonObject wrong_sha = good_marks;
  wrong_sha.insert("sha256", QString(64, QLatin1Char('0')));
  server.stored_landmarks.insert(front_key, wrong_sha);
  CHECK(reselect_testa());
  CHECK(canvas_placed().isEmpty());
  CHECK(lab.status_label()->text().contains("Stale marks") && lab.status_label()->text().contains("sha256"));
  CHECK(lab.pane2d()->readings().basis == "none");  // no ruler from another image's crown and floor
  QJsonObject wrong_size = good_marks;
  wrong_size.insert("image_size", QJsonObject{{"width", 100}, {"height", 200}});
  server.stored_landmarks.insert(front_key, wrong_size);
  CHECK(reselect_testa());
  CHECK(canvas_placed().isEmpty());
  CHECK(lab.status_label()->text().contains("Stale marks") && lab.status_label()->text().contains("100x200"));
  CHECK(server.count("POST", "/figure-lab/landmarks") == posts_before_reload);  // nor posted back
  server.stored_landmarks.insert(front_key, good_marks);

  // ---- the served file no longer matches the card's lock ----
  server.art_changed = true;
  CHECK(reselect_testa());
  CHECK(lab.pane2d()->hasImage() && !lab.concept_may_be_masked());
  CHECK(lab.status_label()->text().contains("does not match the card's lock"));
  CHECK(lab.status_label()->text().contains("Stale marks"));  // the stored marks name the old bytes
  CHECK(canvas_placed().isEmpty());
  server.art_changed = false;

  // ---- the user moves a line before the stored marks arrive: the edit is kept ----
  server.defer << "/figure-lab/landmarks?id=testa&asset=concept";
  CHECK(reselect_testa());
  CHECK(server.waiting.size() == 1);
  QJsonObject moved = placed;
  moved.insert("bands", QJsonObject{{"bust", 0.74}, {"waist", 0.56}, {"hips", 0.48}});
  CHECK(lab.pane2d()->setLandmarksJson(moved, &error));
  CHECK(lab.landmarks_pending());
  server.defer.clear();
  server.release();
  CHECK(near(canvas_band("waist"), 0.56, 1e-4));
  lab.flush_landmarks();
  CHECK(server.count("POST", "/figure-lab/landmarks") == posts_before_reload + 1);
  CHECK(near(server.last_body("/figure-lab/landmarks").value("bands").toObject().value("waist").toDouble(), 0.56, 1e-4));

  // ---- Safe Share: the art may be a mask, so its marks and 2D readings are not saved ----
  rp::dashboard::common::LayoutStore::save_filter_bool("atlas", "safe_share", true);
  CHECK(lab.select_subject("probe_b") && lab.select_subject("testa"));
  CHECK(server.last_path("/cast/art?") == "/cast/art?id=testa&index=0&safe=1");
  CHECK(lab.concept_may_be_masked());
  // The mask's bytes are not the art's: the art's stored marks are not applied to it.
  CHECK(canvas_placed().isEmpty());
  CHECK(lab.status_label()->text().contains("Stale marks"));
  const int lm_posts = server.count("POST", "/figure-lab/landmarks");
  const int proposals = server.count("POST", "/figure-lab/proposals");
  CHECK(lab.pane2d()->setLandmarksJson(placed, &error));
  lab.flush_landmarks();
  CHECK(server.count("POST", "/figure-lab/landmarks") == lm_posts);
  CHECK(lab.status_label()->text().contains("Safe Share"));
  lab.set_proposal_source(0);
  lab.save_button()->click();
  CHECK(server.count("POST", "/figure-lab/proposals") == proposals);
  CHECK(lab.reply_label()->text().contains("Safe Share"));
  lab.set_proposal_source(1);  // the model's readings are still fine
  lab.save_button()->click();
  CHECK(server.count("POST", "/figure-lab/proposals") == proposals + 1);
  lab.set_proposal_source(0);
  // Safe Share on, but the art is T0 and is sent itself: its sha256 matches the card's lock,
  // so it is not taken for a mask and its stored marks apply.
  server.safe_serves_art = true;
  CHECK(reselect_testa());
  CHECK(!lab.concept_may_be_masked());
  CHECK(canvas_placed().contains(QJsonValue("waist")) && near(canvas_band("waist"), 0.56, 1e-4));
  server.safe_serves_art = false;
  rp::dashboard::common::LayoutStore::save_filter_bool("atlas", "safe_share", false);

  // ---- a subject with neither concept nor model ----
  CHECK(lab.select_subject("probe_b"));
  CHECK(!lab.showing_canvas() && !lab.showing_model());
  CHECK(lab.empty2d_label()->text().contains("no locked concept art"));
  CHECK(lab.empty3d_label()->text().contains("no model"));
  lab.refresh_readings();
  CHECK(lab.readings_table()->item(1, 1)->text() == "no concept");
  CHECK(lab.readings_table()->item(1, 2)->text() == "no model");
  const int before_empty = server.count("POST", "/figure-lab/proposals");
  lab.save_button()->click();  // nothing to read: no request
  CHECK(server.count("POST", "/figure-lab/proposals") == before_empty);

  // ---- a model and no concept: the model's stored marks set the 3D band heights ----
  CHECK(lab.select_subject("probe_c"));
  CHECK(!lab.showing_canvas() && lab.showing_model());
  CHECK(lab.model_asset() == "model:kimi:probe_c_kimi.glb");
  CHECK(server.count("GET", "/figure-lab/landmarks?id=probe_c&asset=model%3Akimi%3Aprobe_c_kimi.glb") == 1);
  {
    const auto at = lab.pane3d()->profile().band_at;
    CHECK(near(at[kWaist], 0.60, 1e-6) && near(at[kHips], 0.50, 1e-6) && near(at[kBust], 0.72, 1e-6));
  }
  CHECK(same_profile(lab.shared_profile(), lab.pane3d()->profile()));
  CHECK(lab.proposal_source() == 1);  // the view that has something
  lab.pane3d()->flush();
  lab.save_button()->click();
  CHECK(server.count("POST", "/figure-lab/proposals") == before_empty + 1);
  prop = server.last_body("/figure-lab/proposals");
  dump("proposal_3d_marked.json", prop);
  CHECK(prop.value("id").toString() == "probe_c" && prop.value("asset").toString() == "model:kimi:probe_c_kimi.glb");
  check_readings_block(prop.value("before").toObject(), __LINE__);
  {
    const QJsonObject before = prop.value("before").toObject();
    CHECK(before.value("waist").toObject().value("station_source").toString() == "marked");
    CHECK(before.value("hips").toObject().value("station_source").toString() == "marked");
    CHECK(before.value("bust").toObject().value("station_source").toString() == "proxy");
    CHECK(near(prop.value("profile").toObject().value("band_at").toObject().value("waist").toDouble(), 0.60, 1e-4));
  }
  lab.set_proposal_source(0);

  // ---- a reload whose cards no longer hold the shown subject clears both views ----
  CHECK(lab.select_subject("testa"));
  CHECK(lab.pane2d()->hasImage() && lab.pane3d()->hasModel());
  server.with_testa = false;
  lab.reload();
  CHECK(lab.subject_list()->topLevelItemCount() == 2);
  CHECK(lab.current_id().isEmpty());
  CHECK(!lab.pane2d()->hasImage() && !lab.pane3d()->hasModel());
  CHECK(!lab.showing_canvas() && !lab.showing_model());
  CHECK(lab.concept_asset().isEmpty() && lab.model_asset().isEmpty());
  CHECK(lab.status_label()->text().contains("testa is not among them"));
  lab.refresh_readings();
  CHECK(lab.readings_table()->item(1, 1)->text() == "no concept");
  CHECK(lab.readings_table()->item(1, 2)->text() == "no model");
  server.with_testa = true;
  lab.reload();
  CHECK(lab.subject_list()->topLevelItemCount() == 3 && lab.current_id().isEmpty());
  // A reload that still holds the subject shows it again.
  CHECK(lab.select_subject("testa"));
  lab.reload();
  CHECK(lab.current_id() == "testa" && lab.pane2d()->hasImage() && lab.pane3d()->hasModel());

  // ---- trait map ----
  lab.show_traitmap();
  settle();
  CHECK(server.count("GET", "/figure-lab/traitmap?") == 1);
  CHECK(server.last_path("/figure-lab/traitmap?") == "/figure-lab/traitmap?x=height_class&y=build");
  TraitMapGrid* grid = lab.trait_grid();
  CHECK(grid->hasMap());
  CHECK(grid->map().empty.size() == 1 && lab.empty_cells()->count() == 1);
  CHECK(lab.empty_cells()->item(0)->text() == "short x athletic");
  CHECK(lab.unknown_label()->text().contains(": 1,") && lab.unknown_label()->text().contains("teste"));
  CHECK(grid->idsAt(0, 1).isEmpty());  // short x athletic: the empty cell
  CHECK(grid->tooltipAt(0, 1).contains("Empty"));
  CHECK(grid->tooltipAt(2, 0).contains("probe_b"));
  // Colour: one hue, darker for more.
  CHECK(TraitMapGrid::countColor(3, 3).lightnessF() < TraitMapGrid::countColor(1, 3).lightnessF());
  CHECK(!TraitMapGrid::countColor(0, 3).isValid());
  // Click average x athletic: its subject is selected in the list and loaded.
  const QRect cell = grid->cellRect(1, 1);
  QMouseEvent release(QEvent::MouseButtonRelease, QPointF(cell.center()), grid->mapToGlobal(QPointF(cell.center())),
                      Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
  QApplication::sendEvent(grid, &release);
  CHECK(lab.selected_ids() == QStringList({"testa"}));
  CHECK(lab.current_id() == "testa");
  // Split picker.
  lab.split_picker()->setCurrentText("bust");
  lab.reload_traitmap();
  CHECK(server.last_path("/figure-lab/traitmap?") == "/figure-lab/traitmap?x=height_class&y=build&split=bust");
  CHECK(grid->map().split_field == "bust");
  // x == y is refused here, before the server would.
  const int asked = server.count("GET", "/figure-lab/traitmap?");
  lab.y_picker()->setCurrentText("height_class");
  lab.reload_traitmap();
  CHECK(server.count("GET", "/figure-lab/traitmap?") == asked);
  lab.y_picker()->setCurrentText("build");
  lab.reload_traitmap();
  settle(120);
  CHECK(save_shot(lab, shots, "traitmap-smoke.png"));

  // ---- V-03 layout fit at 1280x800 content width (~1010x720 inside the shell) ----
  {
    lab.show_studio();
    lab.resize(1010, 720);
    settle(60);
    CHECK(lab.minimumSizeHint().width() <= 1010);
    auto* sliders = lab.findChild<QWidget*>(QStringLiteral("figureLabSliders"));
    CHECK(sliders != nullptr);
    if (sliders) {
      const QPoint sliders_br = sliders->mapTo(&lab, sliders->rect().bottomRight());
      CHECK(sliders_br.x() <= lab.width());
    }
    const QPoint save_br = lab.save_button()->mapTo(&lab, lab.save_button()->rect().bottomRight());
    const QPoint lock_br = lab.ratio_lock_box()->mapTo(&lab, lab.ratio_lock_box()->rect().bottomRight());
    CHECK(save_br.x() <= lab.width());
    CHECK(lock_br.x() <= lab.width());
  }

  // ---- HITL-DASH Sketch Proportion Check ----
  {
    lab.show_sketch_check();
    lab.resize(1280, 800);
    settle(60);
    SketchCheckPanel* sk = lab.sketch_check_panel();
    CHECK(sk != nullptr);
    if (sk) {
      CHECK(sk->selected_card_id() == "testa");

      // Draw a local pencil-style figure sketch on paper (360x680) and save to a temp PNG.
      QImage sketch(360, 680, QImage::Format_ARGB32);
      sketch.fill(QColor(0xf4, 0xf1, 0xe8));
      {
        QPainter sp(&sketch);
        sp.setRenderHint(QPainter::Antialiasing, true);
        sp.setPen(QPen(QColor(0x3a, 0x38, 0x34), 2.5));
        sp.drawEllipse(QPointF(180, 76), 24, 34);                  // head (top=42, chin=110)
        sp.drawLine(QPointF(170, 110), QPointF(170, 134));          // neck
        sp.drawLine(QPointF(190, 110), QPointF(190, 134));
        sp.drawLine(QPointF(112, 138), QPointF(248, 138));          // shoulders
        sp.drawPolygon(QPolygonF({QPointF(112, 138), QPointF(248, 138),
                                  QPointF(236, 206), QPointF(216, 260),
                                  QPointF(244, 322), QPointF(116, 322),
                                  QPointF(144, 260), QPointF(124, 206)}));
        sp.drawLine(QPointF(124, 322), QPointF(146, 488));          // left leg
        sp.drawLine(QPointF(146, 488), QPointF(152, 636));
        sp.drawLine(QPointF(236, 322), QPointF(214, 488));          // right leg
        sp.drawLine(QPointF(214, 488), QPointF(208, 636));
        sp.drawLine(QPointF(140, 636), QPointF(165, 636));          // feet
        sp.drawLine(QPointF(195, 636), QPointF(220, 636));
      }
      QTemporaryDir tmp_dir;
      CHECK(tmp_dir.isValid());
      const QString sketch_path = tmp_dir.filePath(QStringLiteral("manual_sketch.png"));
      CHECK(sketch.save(sketch_path, "PNG"));
      CHECK(sk->load_sketch_file(sketch_path));
      settle(40);

      // Verify the loaded sketch image is preserved untouched (zero auto-warp/auto-draw).
      const QImage loaded_before = sk->canvas()->image();
      CHECK(!loaded_before.isNull());
      CHECK(loaded_before.size() == sketch.size());

      auto click_img = [&](double ix, double iy) {
        const QPointF wp = sk->canvas()->image_to_widget(QPointF(ix, iy));
        const QPointF gp = sk->canvas()->mapToGlobal(wp);
        QMouseEvent press(QEvent::MouseButtonPress, wp, gp, Qt::LeftButton, Qt::LeftButton,
                          Qt::NoModifier);
        QMouseEvent rel(QEvent::MouseButtonRelease, wp, gp, Qt::LeftButton, Qt::NoButton,
                        Qt::NoModifier);
        QApplication::sendEvent(sk->canvas(), &press);
        QApplication::sendEvent(sk->canvas(), &rel);
      };
      auto drag_span_img = [&](double lx, double rx, double iy) {
        const QPointF w0 = sk->canvas()->image_to_widget(QPointF(lx, iy));
        const QPointF w1 = sk->canvas()->image_to_widget(QPointF(rx, iy));
        QMouseEvent press(QEvent::MouseButtonPress, w0, sk->canvas()->mapToGlobal(w0),
                          Qt::LeftButton, Qt::LeftButton, Qt::NoModifier);
        QMouseEvent move(QEvent::MouseMove, w1, sk->canvas()->mapToGlobal(w1), Qt::LeftButton,
                         Qt::LeftButton, Qt::NoModifier);
        QMouseEvent rel(QEvent::MouseButtonRelease, w1, sk->canvas()->mapToGlobal(w1),
                        Qt::LeftButton, Qt::NoButton, Qt::NoModifier);
        QApplication::sendEvent(sk->canvas(), &press);
        QApplication::sendEvent(sk->canvas(), &move);
        QApplication::sendEvent(sk->canvas(), &rel);
      };

      // Place all 10 landmarks interactively on the canvas (auto-advance picks each in order).
      click_img(180, 42);               // Crown
      click_img(180, 118);              // Chin (slightly longer head -> measurable positive delta)
      click_img(112, 138);              // L Shoulder
      click_img(248, 138);              // R Shoulder
      drag_span_img(124, 236, 206);     // Bust (with L-R span)
      drag_span_img(144, 216, 260);     // Waist (with L-R span)
      drag_span_img(116, 244, 322);     // Hip (with L-R span)
      click_img(180, 346);              // Crotch
      click_img(146, 488);              // Knee
      click_img(180, 636);              // Heel
      settle(40);

      CHECK(sk->model().placed_count() == 10);
      CHECK(sk->canvas()->image() == loaded_before);  // zero auto-modification of sketch pixels
      CHECK(near(sk->model().mark(SketchLandmark::Crown).y, 42.0, 2.0));
      CHECK(near(sk->model().mark(SketchLandmark::Heel).y, 636.0, 2.0));

      const SketchProportionReport rep = sk->report();
      CHECK(rep.has_stature && rep.measured_head_units.has_value());
      CHECK(sk->delta_table()->rowCount() >= 10);
      CHECK(sk->delta_table()->item(0, 3)->text().contains(QStringLiteral("%H")));
      CHECK(sk->ruler_checkbox()->isChecked() && sk->ruler_guide());

      // Check 1280x800 layout unclipped, then save the 1280x800 verification screenshot.
      const QPoint tbl_br =
          sk->delta_table()->mapTo(&lab, sk->delta_table()->rect().bottomRight());
      CHECK(tbl_br.x() <= lab.width());
      settle(60);
      CHECK(save_shot(lab, shots, "sketch-check-1280x800.png"));

      // Undo and clear controls work cleanly.
      CHECK(sk->undo_button()->isEnabled());
      sk->undo_button()->click();
      CHECK(sk->model().placed_count() == 9);
      sk->clear_button()->click();
      CHECK(sk->model().placed_count() == 0);
      sk->undo_button()->click();
      CHECK(sk->model().placed_count() == 9);

      // Also confirm zero horizontal clipping at 1010x720 content width.
      lab.resize(1010, 720);
      settle(40);
      const QPoint tbl_br_narrow =
          sk->delta_table()->mapTo(&lab, sk->delta_table()->rect().bottomRight());
      CHECK(tbl_br_narrow.x() <= lab.width());
    }
  }

  if (g_failures) {
    std::cerr << g_failures << " check(s) failed\n";
    return 1;
  }
  std::cout << "figure_lab_screen_gui_smoke: all checks passed (" << server.asked.size() << " requests)\n";
  return 0;
}
