// Renders one real Kimi character GLB (read in place from the host checkout, never copied)
// front and side with +5 % hips over the ghost, with the card's height and bust grade read
// from her card (read only). Saves ~/RoguePlay-Data/screenshots/figure-lab/view3d-real.png for
// Overseer Cross. Exits 77 (skipped) when the model or card is not there.

#include <QApplication>
#include <QDir>
#include <QDirIterator>
#include <QElapsedTimer>
#include <QFile>
#include <QImage>
#include <QPainter>
#include <QTextStream>

#include <filesystem>
#include <iostream>
#include <string>

#include "screens/figure_lab/view3d/figure_view3d.hpp"
#include "support/isolated_settings.hpp"

using namespace rp::dashboard::figure_lab;

namespace {

int g_failures = 0;

void expect(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

QString strip(QString v) {
  v = v.trimmed();
  if (v.startsWith(QLatin1Char('"')) && v.endsWith(QLatin1Char('"')) && v.size() >= 2) v = v.mid(1, v.size() - 2);
  if (v == QLatin1String("null") || v.compare(QLatin1String("tbd"), Qt::CaseInsensitive) == 0) return {};
  return v;
}

// The card with `id: <id>` under docs/design/characters, its stats block only. Read only.
bool read_card(const QString& cards_dir, const QString& id, CardTargets& out) {
  QDirIterator it(cards_dir, {QStringLiteral("*.md")}, QDir::Files, QDirIterator::Subdirectories);
  while (it.hasNext()) {
    QFile f(it.next());
    if (!f.open(QIODevice::ReadOnly | QIODevice::Text)) continue;
    QTextStream in(&f);
    bool front = false, is_card = false, in_stats = false;
    CardTargets t;
    t.id = id.toStdString();
    int line_no = 0;
    while (!in.atEnd()) {
      const QString line = in.readLine();
      ++line_no;
      if (line.trimmed() == QLatin1String("---")) {
        if (front) break;
        front = line_no == 1;
        continue;
      }
      if (!front) break;
      if (line.startsWith(QLatin1String("id:"))) is_card = strip(line.mid(3)) == id;
      if (!line.startsWith(QLatin1Char(' '))) in_stats = line.startsWith(QLatin1String("stats:"));
      if (!in_stats) continue;
      const QString l = line.trimmed();
      const int colon = l.indexOf(QLatin1Char(':'));
      if (colon < 0) continue;
      const QString key = l.left(colon), value = strip(l.mid(colon + 1));
      if (key == QLatin1String("height_cm") && !value.isEmpty()) t.height_cm = value.toDouble();
      if (key == QLatin1String("height_class")) t.height_class = value.toStdString();
      if (key == QLatin1String("build")) t.build = value.toStdString();
      if (key == QLatin1String("bust")) t.bust_grade = value.toStdString();
    }
    if (is_card) {
      out = t;
      return true;
    }
  }
  return false;
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  const QString repo = QStringLiteral(FIGLAB_REPO_ROOT);
  const QString id = QStringLiteral("aurora");
  const QString glb = repo + QStringLiteral("/game/art/models/characters/aurora/kimi/aurora_kimi.glb");
  const QString cards = repo + QStringLiteral("/docs/design/characters");
  if (repo.isEmpty() || !QFile::exists(glb)) {
    std::cout << "SKIPPED: " << glb.toStdString() << " is not there\n";
    return 77;
  }
  CardTargets card;
  if (!read_card(cards, id, card)) {
    std::cout << "SKIPPED: no card with id " << id.toStdString() << " under " << cards.toStdString() << "\n";
    return 77;
  }
  std::cout << "card " << card.id << ": height_cm " << (card.height_cm ? std::to_string(*card.height_cm) : "null")
            << ", height_class " << card.height_class << ", build " << card.build << ", bust " << card.bust_grade
            << "\n";

  FigureView3D view;
  QElapsedTimer t;
  t.start();
  const bool loaded = view.loadGlb(glb);
  expect(loaded, "the Kimi GLB loads: " + view.lastError().toStdString());
  std::cout << "load " << t.elapsed() << " ms, " << view.originalMesh().triangle_count() << " triangles, height "
            << view.originalMesh().height << " units\n";
  expect(!view.originalMesh().truncated, "read whole");
  view.setTargets(card);
  FigureProfile p;
  p.band(Band::Hips).width = 1.05;
  p.band(Band::Hips).depth = 1.05;
  view.setProfile(p);
  view.setGhost(true, 0.35);
  view.setOverlay(true);

  const QSize sz(640, 900);
  t.restart();
  const QImage front = view.renderImage(sz, FigureView::Front);
  const qint64 front_ms = t.elapsed();
  t.restart();
  const QImage side = view.renderImage(sz, FigureView::Side);
  std::cout << "render front " << front_ms << " ms (includes apply + measure), side " << t.elapsed() << " ms\n";

  const FigureReadings& r = view.readings();
  std::cout << "scale " << scale_basis_name(r.scale.basis) << ": " << r.scale.note << "\n";
  for (Band b : kBands) {
    const MeshBandReading& was = r.original[static_cast<std::size_t>(b)];
    const MeshBandReading& now = r.adjusted[static_cast<std::size_t>(b)];
    std::cout << "  " << band_name(b) << ": width " << was.m.width_cm.value_or(-1) << " -> "
              << now.m.width_cm.value_or(-1) << " cm, depth " << was.m.depth_cm.value_or(-1) << " -> "
              << now.m.depth_cm.value_or(-1) << " cm, spans " << now.spans << ", " << confidence_name(now.m.confidence)
              << ", target " << now.target;
    for (const auto& why : now.m.reasons) std::cout << "; " << why;
    std::cout << "\n";
  }
  const double hips0 = r.original[2].m.width_units, hips1 = r.adjusted[2].m.width_units;
  expect(hips1 > hips0 * 1.03, "+5 % hips shows in the hip reading");

  QImage sheet(sz.width() * 2, sz.height(), QImage::Format_ARGB32);
  sheet.fill(Qt::black);
  {
    QPainter painter(&sheet);
    painter.drawImage(0, 0, front);
    painter.drawImage(sz.width(), 0, side);
  }
  const QString dir = QDir::homePath() + QStringLiteral("/RoguePlay-Data/screenshots/figure-lab");
  QDir().mkpath(dir);
  const QString out = dir + QStringLiteral("/view3d-real.png");
  expect(sheet.save(out), "screenshot saved");
  std::cout << "saved " << out.toStdString() << " (" << sheet.width() << "x" << sheet.height() << ")\n";

  if (g_failures) {
    std::cerr << g_failures << " failure(s)\n";
    return 1;
  }
  std::cout << "figure_lab_view3d_real_render: all passed\n";
  return 0;
}
