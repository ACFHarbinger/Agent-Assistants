#include "screens/figure_lab/screen/figure_lab_m3.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QSignalBlocker>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QJsonValue>
#include <QLabel>
#include <QPainter>
#include <QPixmap>
#include <QPushButton>
#include <QSlider>
#include <QTabWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>

#include "screens/figure_lab/core/honest.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::figure_lab {
namespace {

QLabel* wrap(const QString& text, QWidget* parent) {
  auto* l = new QLabel(text, parent);
  l->setWordWrap(true);
  l->setTextInteractionFlags(Qt::TextSelectableByMouse);
  return l;
}

std::optional<double> span_pct(const ScreenReading& s, double height) {
  if (!s.present || height <= 0) return std::nullopt;
  const QJsonValue w = s.before_json.value(QStringLiteral("width_units"));
  const QJsonValue d = s.before_json.value(QStringLiteral("depth_units"));
  const double units = w.isDouble() ? w.toDouble() : (d.isDouble() ? d.toDouble() : 0);
  if (units <= 0) return std::nullopt;
  return 100.0 * units / height;
}

std::optional<double> span_units(const ScreenReading& s, bool after) {
  if (!s.present) return std::nullopt;
  const QJsonObject& o = after ? s.after_json : s.before_json;
  const QJsonValue w = o.value(QStringLiteral("width_units"));
  const QJsonValue d = o.value(QStringLiteral("depth_units"));
  if (w.isDouble() && w.toDouble() > 0) return w.toDouble();
  if (d.isDouble() && d.toDouble() > 0) return d.toDouble();
  return std::nullopt;
}

QImage silhouette_of(const QImage& src, int height_px) {
  if (src.isNull() || height_px <= 0) return {};
  QImage scaled = src.scaledToHeight(height_px, Qt::SmoothTransformation);
  QImage out(scaled.size(), QImage::Format_ARGB32);
  out.fill(Qt::transparent);
  for (int y = 0; y < scaled.height(); ++y) {
    for (int x = 0; x < scaled.width(); ++x) {
      const QRgb p = scaled.pixel(x, y);
      if (qAlpha(p) > 16) out.setPixel(x, y, qRgba(220, 220, 230, 255));
    }
  }
  return out;
}

QImage wipe_images(const QImage& left, const QImage& right, double curtain, bool contour) {
  if (left.isNull() && right.isNull()) return {};
  const QImage a = left.isNull() ? right : left;
  const QImage b = right.isNull() ? left : right;
  const QSize size(std::max(a.width(), b.width()), std::max(a.height(), b.height()));
  QImage out(size, QImage::Format_ARGB32);
  out.fill(QColor(0x1b, 0x1d, 0x22));
  QPainter p(&out);
  const QImage as = a.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  const QImage bs = b.scaled(size, Qt::KeepAspectRatio, Qt::SmoothTransformation);
  p.drawImage(0, 0, as);
  const int cut = static_cast<int>(std::lround(curtain * size.width()));
  p.setClipRect(cut, 0, size.width() - cut, size.height());
  p.drawImage(0, 0, bs);
  p.setClipping(false);
  p.setPen(QPen(QColor(255, 210, 80), 2));
  p.drawLine(cut, 0, cut, size.height());
  if (contour) {
    p.setPen(QPen(QColor(80, 220, 255, 180), 1));
    for (int y = 1; y < std::min(as.height(), bs.height()) - 1; y += 2) {
      for (int x = 1; x < std::min(as.width(), bs.width()) - 1; x += 2) {
        const int da = qAlpha(as.pixel(x, y));
        const int db = qAlpha(bs.pixel(x, y));
        if (std::abs(da - db) > 40) p.drawPoint(x, y);
      }
    }
  }
  return out;
}

}  // namespace

M3Panel::M3Panel(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("figureLabM3"));
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  tabs_ = new QTabWidget(this);
  tabs_->addTab(build_adjust(), QStringLiteral("Adjust"));
  tabs_->addTab(build_compare(), QStringLiteral("Compare"));
  tabs_->addTab(build_lineup(), QStringLiteral("Lineup"));
  tabs_->addTab(build_versions(), QStringLiteral("Versions"));
  layout->addWidget(tabs_, 1);
  status_ = wrap(QStringLiteral("M3: pick a subject. Missing marks stay missing."), this);
  status_->setObjectName(QStringLiteral("figureLabM3Status"));
  layout->addWidget(status_);
}

QWidget* M3Panel::build_adjust() {
  auto* page = new QWidget(this);
  auto* v = new QVBoxLayout(page);
  ui::theme_gaps(page, v, "space_xs");
  auto* row = new QHBoxLayout();
  ui::theme_gaps(page, row, "space_sm");
  auto* snap = new QPushButton(QStringLiteral("Snap to grade"), page);
  snap->setObjectName(QStringLiteral("figureLabSnapGrade"));
  connect(snap, &QPushButton::clicked, this, &M3Panel::snapGrade);
  row->addWidget(snap);
  silhouette_ = new QCheckBox(QStringLiteral("Keep silhouette"), page);
  adjacent_ = new QCheckBox(QStringLiteral("Couple adjacent bands"), page);
  connect(silhouette_, &QCheckBox::toggled, this, [this](bool on) {
    couple_ = on ? CoupleMode::Silhouette : (adjacent_->isChecked() ? CoupleMode::Adjacent : CoupleMode::None);
    rebuild();
  });
  connect(adjacent_, &QCheckBox::toggled, this, [this](bool on) {
    couple_ = on ? CoupleMode::Adjacent : (silhouette_->isChecked() ? CoupleMode::Silhouette : CoupleMode::None);
    rebuild();
  });
  row->addWidget(silhouette_);
  row->addWidget(adjacent_);
  row->addStretch(1);
  v->addLayout(row);
  auto* snaps = new QHBoxLayout();
  ui::theme_gaps(page, snaps, "space_xs");
  for (int i = 0; i < 4; ++i) {
    auto* b = new QPushButton(QStringLiteral("Snap %1").arg(i + 1), page);
    b->setObjectName(QStringLiteral("figureLabSnapshot%1").arg(i + 1));
    connect(b, &QPushButton::clicked, this, [this, i]() { stash(i); });
    snaps->addWidget(b);
    auto* r = new QPushButton(QStringLiteral("Flip %1").arg(i + 1), page);
    connect(r, &QPushButton::clicked, this, [this, i]() { recall(i); });
    snaps->addWidget(r);
  }
  snaps->addStretch(1);
  v->addLayout(snaps);
  adjust_ = wrap(QStringLiteral("Adjust: waiting for a figure."), page);
  adjust_->setObjectName(QStringLiteral("figureLabAdjust"));
  v->addWidget(adjust_);
  squint_ = new QLabel(page);
  squint_->setObjectName(QStringLiteral("figureLabSquint"));
  squint_->setMinimumHeight(160);
  v->addWidget(squint_);
  turnaround_ = new QLabel(page);
  turnaround_->setObjectName(QStringLiteral("figureLabTurnaround"));
  turnaround_->setMinimumHeight(120);
  v->addWidget(turnaround_);
  v->addStretch(1);
  return page;
}

QWidget* M3Panel::build_compare() {
  auto* page = new QWidget(this);
  auto* v = new QVBoxLayout(page);
  auto* row = new QHBoxLayout();
  wipe_slider_ = new QSlider(Qt::Horizontal, page);
  wipe_slider_->setObjectName(QStringLiteral("figureLabWipe"));
  wipe_slider_->setRange(0, 100);
  wipe_slider_->setValue(50);
  connect(wipe_slider_, &QSlider::valueChanged, this, [this](int v) {
    wipe_.curtain = v / 100.0;
    rebuild();
  });
  contour_ = new QCheckBox(QStringLiteral("Difference contour"), page);
  connect(contour_, &QCheckBox::toggled, this, [this](bool on) {
    wipe_.contour = on;
    rebuild();
  });
  focal_box_ = new QComboBox(page);
  focal_box_->setObjectName(QStringLiteral("figureLabFocal"));
  focal_box_->addItems({QStringLiteral("Orthographic"), QStringLiteral("Game 35 mm"),
                        QStringLiteral("Portrait 85 mm")});
  connect(focal_box_, &QComboBox::currentIndexChanged, this, [this](int i) {
    focal_ = i == 2 ? FocalPreset::Portrait85 : (i == 1 ? FocalPreset::Game35 : FocalPreset::Orthographic);
    emit focalChanged(i);
    rebuild();
  });
  peg_box_ = new QComboBox(page);
  peg_box_->addItems({QStringLiteral("crown"), QStringLiteral("eyes"), QStringLiteral("floor"),
                      QStringLiteral("bust line")});
  connect(peg_box_, &QComboBox::currentTextChanged, this, [this](const QString& t) {
    peg_ = t;
    rebuild();
  });
  bookmark_box_ = new QComboBox(page);
  bookmark_box_->addItems({QStringLiteral("full figure"), QStringLiteral("eyes"),
                           QStringLiteral("bust line"), QStringLiteral("hem")});
  connect(bookmark_box_, &QComboBox::currentTextChanged, this, [this](const QString& t) {
    bookmark_ = t;
    rebuild();
  });
  auto* restore = new QPushButton(QStringLiteral("Restore view"), page);
  connect(restore, &QPushButton::clicked, this, [this]() { emit restoreView(); });
  row->addWidget(new QLabel(QStringLiteral("Wipe"), page));
  row->addWidget(wipe_slider_, 1);
  row->addWidget(contour_);
  row->addWidget(focal_box_);
  row->addWidget(peg_box_);
  row->addWidget(bookmark_box_);
  row->addWidget(restore);
  v->addLayout(row);
  wipe_view_ = new QLabel(page);
  wipe_view_->setObjectName(QStringLiteral("figureLabWipeView"));
  wipe_view_->setMinimumHeight(180);
  v->addWidget(wipe_view_);
  light_ = new QLabel(page);
  light_->setObjectName(QStringLiteral("figureLabLight"));
  light_->setMinimumHeight(140);
  v->addWidget(light_);
  compare_ = wrap(QStringLiteral("Compare: waiting."), page);
  compare_->setObjectName(QStringLiteral("figureLabCompare"));
  v->addWidget(compare_);
  v->addStretch(1);
  return page;
}

QWidget* M3Panel::build_lineup() {
  auto* page = new QWidget(this);
  auto* v = new QVBoxLayout(page);
  auto* row = new QHBoxLayout();
  same_height_ = new QCheckBox(QStringLiteral("Same height"), page);
  same_height_->setObjectName(QStringLiteral("figureLabSameHeight"));
  connect(same_height_, &QCheckBox::toggled, this, [this](bool on) {
    height_mode_ = on ? HeightMode::Same : HeightMode::Real;
    rebuild();
  });
  auto* station = new QPushButton(QStringLiteral("Use this station on the lineup"), page);
  station->setObjectName(QStringLiteral("figureLabCopyStation"));
  connect(station, &QPushButton::clicked, this, &M3Panel::copyStation);
  neighbour_box_ = new QComboBox(page);
  neighbour_box_->setObjectName(QStringLiteral("figureLabNeighbour"));
  connect(neighbour_box_, &QComboBox::currentTextChanged, this, [this](const QString& t) {
    neighbour_ = t;
    emit neighbourChosen(t);
    rebuild();
  });
  row->addWidget(same_height_);
  row->addWidget(station);
  row->addWidget(new QLabel(QStringLiteral("Stand next to"), page));
  row->addWidget(neighbour_box_, 1);
  v->addLayout(row);
  lineup_ = wrap(QStringLiteral("Lineup: waiting for subjects."), page);
  lineup_->setObjectName(QStringLiteral("figureLabLineup"));
  v->addWidget(lineup_, 1);
  return page;
}

QWidget* M3Panel::build_versions() {
  auto* page = new QWidget(this);
  auto* v = new QVBoxLayout(page);
  onion_ = new QSlider(Qt::Horizontal, page);
  onion_->setObjectName(QStringLiteral("figureLabOnion"));
  onion_->setRange(0, 0);
  connect(onion_, &QSlider::valueChanged, this, [this](int) { rebuild(); });
  v->addWidget(onion_);
  versions_ = wrap(QStringLiteral("Versions: waiting."), page);
  versions_->setObjectName(QStringLiteral("figureLabVersions"));
  v->addWidget(versions_, 1);
  return page;
}

void M3Panel::setLive(const M3Live& live) {
  live_ = live;
  if (neighbour_box_) {
    const QSignalBlocker block(neighbour_box_);
    neighbour_box_->clear();
    neighbour_box_->addItem(QStringLiteral("(none)"));
    for (const Subject& s : live_.subjects) {
      if (s.id != live_.id) neighbour_box_->addItem(s.id);
    }
    if (!neighbour_.isEmpty()) neighbour_box_->setCurrentText(neighbour_);
  }
  if (onion_) {
    const int n = std::max(0, static_cast<int>(live_.subjects.size()) - 1);
    onion_->setMaximum(n);
  }
  rebuild();
}

void M3Panel::applyProfile(const FigureProfile& profile) {
  live_.profile = profile;
  rebuild();
}

void M3Panel::stash(int slot) {
  if (!stash_snapshot(snaps_, slot, live_.profile)) {
    status_->setText(QStringLiteral("Snapshot slot is out of range."));
    return;
  }
  status_->setText(QStringLiteral("Stashed snapshot %1. Keys 1-4 also stash; Shift+1-4 flip.").arg(slot + 1));
}

void M3Panel::recall(int slot) {
  const auto got = recall_snapshot(snaps_, slot);
  if (!got) {
    status_->setText(QStringLiteral("Snapshot %1 is empty.").arg(slot + 1));
    return;
  }
  live_.profile = *got;
  emit profileEdited(*got);
  status_->setText(QStringLiteral("Flipped to snapshot %1. Saving it is a proposal, not a card write.").arg(slot + 1));
  rebuild();
}

void M3Panel::snapGrade() {
  const SnapToGrade g = snap_to_grade(live_.profile, live_.targets.bust_grade);
  live_.profile = g.profile;
  emit profileEdited(g.profile);
  status_->setText(QString::fromStdString(g.note));
  rebuild();
}

void M3Panel::copyStation() {
  emit stationCopied(live_.station);
  status_->setText(QStringLiteral("Copied station %1 of height to the lineup. Size was not copied.")
                       .arg(live_.station, 0, 'f', 3));
}

void M3Panel::rebuild() {
  QStringList adjust;
  const double h2 = live_.concept_image.isNull() ? 0 : live_.concept_image.height();
  for (Band b : kBands) {
    const auto i = static_cast<std::size_t>(b);
    const auto pct = span_pct(live_.read2d.available ? live_.read2d.bands[i] : live_.read3d.bands[i],
                              live_.read2d.available ? h2 : live_.model_height.value_or(0));
    const CaliperPill pill =
        caliper_pill(b, live_.profile.band(b).width, pct, std::nullopt, live_.targets.bust_grade);
    adjust << QString::fromStdString(pill.text);
    const DragPad pad = drag_pad(b, live_.profile.band(b).width, live_.profile.band(b).depth,
                                 span_units(live_.read2d.bands[i], false),
                                 span_units(live_.read2d.bands[i], true),
                                 span_units(live_.read3d.bands[i], false),
                                 span_units(live_.read3d.bands[i], true), pins_.width[i], pins_.depth[i],
                                 live_.has_side || live_.read3d.available);
    adjust << QString::fromStdString(pad.note);
  }
  const HeatMap heat = deformation_heat(live_.profile);
  adjust << QString::fromStdString(heat.note);
  const SnapToGrade grade = snap_to_grade(live_.profile, live_.targets.bust_grade);
  adjust << QString::fromStdString(grade.note);
  if (couple_ == CoupleMode::Silhouette) adjust << QStringLiteral("silhouette lock: height may change, band factors stay");
  if (couple_ == CoupleMode::Adjacent) adjust << QStringLiteral("adjacent coupling on");
  adjust_->setText(adjust.join(QStringLiteral("\n")));

  const SquintFigure sq = squint_figure(live_.id.toStdString(), live_.targets.height_cm,
                                        !live_.concept_image.isNull() || !live_.model.isNull());
  QImage squint_img(480, sq.display_px + 8, QImage::Format_ARGB32);
  squint_img.fill(QColor(0x1b, 0x1d, 0x22));
  {
    QPainter p(&squint_img);
    int x = 8;
    const QImage sil = silhouette_of(!live_.preview.isNull() ? live_.preview : live_.concept_image, sq.display_px);
    if (!sil.isNull()) {
      p.drawImage(x, 4, sil);
      x += sil.width() + 12;
    } else {
      p.setPen(Qt::gray);
      p.drawText(QRect(8, 4, 140, sq.display_px), Qt::AlignCenter, QStringLiteral("no art"));
      x += 152;
    }
    p.setPen(QColor(200, 200, 210));
    p.drawText(x, 20, QString::fromStdString(sq.note));
  }
  squint_->setPixmap(QPixmap::fromImage(squint_img));

  std::vector<std::string> present;
  if (!live_.concept_image.isNull()) present.push_back(live_.pose2d == QStringLiteral("side") ? "side" : "front");
  static const char* kAngle[] = {"front", "side", "back", "three-quarter left", "three-quarter right"};
  for (int i = 0; i < static_cast<int>(live_.turnaround.size()) && i < 5; ++i) {
    if (!live_.turnaround[static_cast<std::size_t>(i)].isNull()) present.push_back(kAngle[i]);
  }
  const auto frames = turnaround_slots(present, live_.pose2d.toStdString(), {});
  QImage strip(640, 110, QImage::Format_ARGB32);
  strip.fill(QColor(0x1b, 0x1d, 0x22));
  {
    QPainter p(&strip);
    for (int i = 0; i < 5; ++i) {
      const QRect cell(8 + i * 126, 8, 118, 94);
      if (frames[static_cast<std::size_t>(i)].present) {
        QImage img;
        if (i < static_cast<int>(live_.turnaround.size())) img = live_.turnaround[static_cast<std::size_t>(i)];
        if (img.isNull() && i == 0) img = live_.concept_image;
        if (img.isNull() && i == 1 && live_.pose2d == QStringLiteral("side")) img = live_.concept_image;
        if (!img.isNull()) p.drawImage(cell, img.scaled(cell.size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
        p.setPen(QColor(180, 220, 180));
      } else {
        p.setPen(QPen(QColor(120, 120, 130), 1, Qt::DashLine));
        p.drawRect(cell);
        p.setPen(QColor(160, 160, 170));
        p.drawText(cell, Qt::AlignCenter, QStringLiteral("missing"));
      }
      p.drawText(cell.adjusted(2, 2, -2, -2), Qt::AlignBottom | Qt::AlignHCenter,
                 QString::fromStdString(frames[static_cast<std::size_t>(i)].angle));
    }
  }
  turnaround_->setPixmap(QPixmap::fromImage(strip));

  const QImage left = !live_.concept_image.isNull() ? live_.concept_image : live_.model;
  const QImage right = !live_.model.isNull() ? live_.model : live_.preview;
  const QImage wiped = wipe_images(left, right, wipe_.curtain, wipe_.contour);
  if (!wiped.isNull()) wipe_view_->setPixmap(QPixmap::fromImage(wiped.scaledToHeight(180, Qt::SmoothTransformation)));
  else wipe_view_->setText(QStringLiteral("Wipe: no concept or model loaded."));

  QImage light_img(480, 140, QImage::Format_ARGB32);
  light_img.fill(QColor(0x1b, 0x1d, 0x22));
  {
    QPainter p(&light_img);
    std::vector<LightLayer> layers;
    if (!live_.concept_image.isNull()) layers.push_back({"concept", live_.pose2d.toStdString(), 0.7, true, ""});
    if (!live_.model.isNull()) layers.push_back({"model", "front", 0.7, true, ""});
    const auto stacked = light_table(layers, "front");
    int drawn = 0;
    for (const LightLayer& layer : stacked) {
      if (!layer.included) continue;
      const QImage& img = layer.id == "model" ? live_.model : live_.concept_image;
      if (img.isNull()) continue;
      p.setOpacity(layer.opacity);
      p.drawImage(QRect(drawn * 10, 0, 200, 140), img);
      ++drawn;
    }
    p.setOpacity(1);
    if (drawn == 0) p.drawText(light_img.rect(), Qt::AlignCenter, QStringLiteral("light table: no matching layer"));
  }
  light_->setPixmap(QPixmap::fromImage(light_img));

  AlignMarks a, b;
  if (!live_.concept_image.isNull()) {
    a.crown = 0;
    a.floor = live_.concept_image.height();
  }
  if (live_.model_height) {
    b.crown = 0;
    b.floor = *live_.model_height;
  }
  const AlignResult aligned = align_on_peg(a, b, peg_.toStdString());
  const auto bm = bookmark_named(bookmark_.toStdString());
  QStringList cmp;
  cmp << QStringLiteral("side-by-side: concept %1, model %2")
             .arg(live_.concept_image.isNull() ? QStringLiteral("missing") : QStringLiteral("loaded"),
                  live_.model.isNull() ? QStringLiteral("missing") : QStringLiteral("loaded"));
  cmp << QString::fromStdString(aligned.note);
  if (bm) cmp << QStringLiteral("bookmark %1 frames %2–%3 of height")
                     .arg(bookmark_)
                     .arg(bm->t0, 0, 'f', 2)
                     .arg(bm->t1, 0, 'f', 2);
  cmp << QStringLiteral("focal: %1").arg(QString::fromLatin1(focal_name(focal_)));
  if (focal_ != FocalPreset::Orthographic) {
    cmp << QStringLiteral("measurement camera is off while a focal length is on; mm and %H blank");
  }
  if (!live_.concept_image.isNull()) {
    cmp << QStringLiteral("2D eye-level guide: mid-crown-to-floor (eye mark missing unless placed)");
  }
  compare_->setText(cmp.join(QStringLiteral("\n")));

  std::vector<LineupFigure> figs;
  std::vector<std::pair<std::string, std::optional<double>>> heights;
  for (const Subject& s : live_.subjects) {
    LineupFigure f;
    f.id = s.id.toStdString();
    f.name = s.name.toStdString();
    f.card_height_cm = s.targets.height_cm;
    f.lineup_height_cm = s.lineup_height_cm;
    f.bust_grade = s.targets.bust_grade;
    f.has_art = !s.concepts.isEmpty() || !s.models.isEmpty();
    figs.push_back(f);
    heights.push_back({f.id, f.card_height_cm});
  }
  LineupStage stage = rp::dashboard::figure_lab::build_lineup(figs, live_.station);
  const auto scales = height_scales(heights, height_mode_);
  QStringList lu;
  lu << QString::fromStdString(stage.note);
  for (std::size_t i = 0; i < stage.figures.size(); ++i) {
    const LineupFigure& f = stage.figures[i];
    QString line = QString::fromStdString(f.id);
    if (f.card_height_cm) line += QStringLiteral("  %1 cm").arg(*f.card_height_cm, 0, 'f', 0);
    else line += QStringLiteral("  height TBD");
    line += QStringLiteral("  bust %1").arg(QString::fromStdString(f.bust_grade));
    if (f.empty_place) line += QStringLiteral("  empty place");
    line += QStringLiteral("  station %1").arg(f.station, 0, 'f', 3);
    if (i < scales.size()) line += QStringLiteral("  scale %1").arg(scales[i].draw_scale, 0, 'f', 3);
    line += QStringLiteral("  ") + QString::fromStdString(f.height_diff);
    lu << line;
  }
  if (!neighbour_.isEmpty() && neighbour_ != QStringLiteral("(none)")) {
    std::optional<double> nh;
    for (const Subject& s : live_.subjects) {
      if (s.id == neighbour_) nh = s.targets.height_cm;
    }
    lu << QString::fromStdString(neighbour_ghost(neighbour_.toStdString(), nh, live_.targets.height_cm).note);
  }
  lineup_->setText(lu.join(QStringLiteral("\n")));

  std::vector<VersionSample> versions;
  std::vector<FormRow> forms;
  forms.push_back({"base", live_.targets.height_cm, ""});
  for (const Subject& s : live_.subjects) {
    if (s.id != live_.id) continue;
    versions.push_back({s.id.toStdString() + "-concept", live_.form.toStdString(),
                        span_pct(live_.read2d.bands[1], h2)});
    if (live_.read3d.available) {
      versions.push_back({s.id.toStdString() + "-model", "base",
                          span_pct(live_.read3d.bands[1], live_.model_height.value_or(0))});
    }
  }
  const DriftChart drift = onion_drift(versions);
  QStringList ver;
  if (!drift.banner.empty()) ver << QString::fromStdString(drift.banner);
  for (std::size_t i = 0; i < drift.labels.size(); ++i) {
    QString line = QString::fromStdString(drift.labels[i]);
    if (drift.waist[i]) line += QStringLiteral("  waist %1 %H").arg(*drift.waist[i], 0, 'f', 2);
    else line += QStringLiteral("  waist not measured");
    ver << line;
  }
  for (const FormRow& row : forms_strip(forms)) ver << QString::fromStdString(row.note);
  std::vector<AngleBand> angles;
  angles.push_back({"front", live_.read2d.bands[0].present ? std::optional<double>(live_.profile.band_at[0]) : std::nullopt,
                    live_.read2d.bands[1].present ? std::optional<double>(live_.profile.band_at[1]) : std::nullopt,
                    live_.read2d.bands[2].present ? std::optional<double>(live_.profile.band_at[2]) : std::nullopt, ""});
  if (live_.read3d.available) {
    angles.push_back({"model-front", live_.profile.band_at[0], live_.profile.band_at[1], live_.profile.band_at[2], ""});
  } else {
    angles.push_back({"side", std::nullopt, std::nullopt, std::nullopt, ""});
  }
  for (const AngleBand& a : angle_strip(angles)) ver << QString::fromStdString(a.note);

  for (Band b : kBands) {
    const auto i = static_cast<std::size_t>(b);
    const auto env = span_pct(live_.read3d.available ? live_.read3d.bands[i] : live_.read2d.bands[i],
                              live_.read3d.available ? live_.model_height.value_or(0) : h2);
    const std::string tick = b == Band::Bust ? live_.targets.bust_grade : std::string();
    ver << QString::fromStdString(station_gauge(b, tick, env, std::nullopt).note);
    const LoopReading loop = section_loop(
        b, live_.read3d.available ? span_units(live_.read3d.bands[i], false) : span_units(live_.read2d.bands[i], false),
        live_.read3d.available ? span_units(live_.read3d.bands[i], false) : std::nullopt, std::nullopt,
        live_.read3d.available);
    ver << QString::fromStdString(loop.note);
  }
  StatureChain chain;
  if (!live_.concept_image.isNull()) {
    chain.crown = 0;
    chain.ankle = live_.concept_image.height();
  }
  ver << QString::fromStdString(stature_ruler(chain).note);
  const ClothingAllowance cloth =
      clothing_allowance(live_.read3d.available ? span_units(live_.read3d.bands[1], false) : std::nullopt,
                         live_.read3d.available ? span_units(live_.read3d.bands[1], false) : std::nullopt,
                         live_.parts_mesh);
  ver << QString::fromStdString(cloth.note);
  versions_->setText(ver.join(QStringLiteral("\n")));

  status_->setText(QStringLiteral("M3 live: %1. Measurements never write a card.")
                       .arg(live_.id.isEmpty() ? QStringLiteral("no subject") : live_.id));
}

}  // namespace rp::dashboard::figure_lab
