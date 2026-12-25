#include "screens/figure_lab/screen/figure_lab_m4.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFile>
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

#include "screens/figure_lab/view3d/figure_bench.hpp"
#include "screens/figure_lab/view3d/figure_proxy.hpp"

namespace rp::dashboard::figure_lab {
namespace {

QLabel* wrap(const QString& text, QWidget* parent) {
  auto* l = new QLabel(text, parent);
  l->setWordWrap(true);
  l->setTextInteractionFlags(Qt::TextSelectableByMouse);
  return l;
}

std::optional<double> span_units(const ScreenReading& s, bool depth) {
  if (!s.present) return std::nullopt;
  const QJsonObject& o = s.before_json;
  const QJsonValue v = o.value(depth ? QStringLiteral("depth_units") : QStringLiteral("width_units"));
  if (v.isDouble() && v.toDouble() > 0) return v.toDouble();
  return std::nullopt;
}

QImage posterize(const QImage& src) {
  if (src.isNull()) return {};
  QImage out = src.convertToFormat(QImage::Format_ARGB32);
  for (int y = 0; y < out.height(); ++y) {
    for (int x = 0; x < out.width(); ++x) {
      const QRgb p = out.pixel(x, y);
      auto q = [](int c) { return (c / 64) * 64; };
      out.setPixel(x, y, qRgba(q(qRed(p)), q(qGreen(p)), q(qBlue(p)), qAlpha(p)));
    }
  }
  return out;
}

QString host_temp_renders() {
  const QByteArray env = qgetenv("ROGUE_PLAY_HOST_ROOT");
  if (!env.isEmpty()) return QString::fromLocal8Bit(env) + QStringLiteral("/temp/renders/figure-lab");
  QDir d(QDir::current());
  for (int i = 0; i < 8; ++i) {
    if (d.exists(QStringLiteral("game/art/models/characters"))) {
      return d.absoluteFilePath(QStringLiteral("temp/renders/figure-lab"));
    }
    if (!d.cdUp()) break;
  }
  return QDir::temp().absoluteFilePath(QStringLiteral("figure-lab-plates"));
}

}  // namespace

M4Panel::M4Panel(QWidget* parent) : QWidget(parent) {
  setObjectName(QStringLiteral("figureLabM4"));
  auto* layout = new QVBoxLayout(this);
  layout->setContentsMargins(0, 0, 0, 0);
  tabs_ = new QTabWidget(this);
  tabs_->addTab(build_proxy(), QStringLiteral("Proxy"));
  tabs_->addTab(build_blend(), QStringLiteral("Blend"));
  tabs_->addTab(build_look(), QStringLiteral("Look"));
  tabs_->addTab(build_cast(), QStringLiteral("Cast"));
  layout->addWidget(tabs_, 1);
  status_ = wrap(QStringLiteral("M4: pick a subject. Missing marks stay missing."), this);
  status_->setObjectName(QStringLiteral("figureLabM4Status"));
  layout->addWidget(status_);
}

QWidget* M4Panel::build_proxy() {
  auto* page = new QWidget(this);
  auto* v = new QVBoxLayout(page);
  proxy_ = wrap(QStringLiteral("Proxy: waiting."), page);
  proxy_->setObjectName(QStringLiteral("figureLabProxy"));
  proxy_view_ = new QLabel(page);
  proxy_view_->setObjectName(QStringLiteral("figureLabProxyView"));
  proxy_view_->setMinimumHeight(80);
  v->addWidget(proxy_);
  v->addWidget(proxy_view_, 1);
  return page;
}

QWidget* M4Panel::build_blend() {
  auto* page = new QWidget(this);
  auto* v = new QVBoxLayout(page);
  auto* row = new QHBoxLayout();
  for (int i = 0; i < 3; ++i) {
    auto* b = new QPushButton(QStringLiteral("Capture ref %1").arg(i + 1), page);
    b->setObjectName(QStringLiteral("figureLabCaptureRef%1").arg(i + 1));
    connect(b, &QPushButton::clicked, this, [this, i] { captureReference(i); });
    row->addWidget(b);
  }
  v->addLayout(row);
  blend_slider_ = new QSlider(Qt::Horizontal, page);
  blend_slider_->setObjectName(QStringLiteral("figureLabBlend"));
  blend_slider_->setRange(0, 100);
  connect(blend_slider_, &QSlider::valueChanged, this, [this](int v) {
    blend_b_ = v / 100.0;
    rebuild();
  });
  v->addWidget(blend_slider_);
  auto* apply = new QPushButton(QStringLiteral("Apply blend"), page);
  apply->setObjectName(QStringLiteral("figureLabApplyBlend"));
  connect(apply, &QPushButton::clicked, this, &M4Panel::applyBlend);
  v->addWidget(apply);
  match_box_ = new QComboBox(page);
  match_box_->setObjectName(QStringLiteral("figureLabMatchRef"));
  match_box_->addItems({QStringLiteral("ref 1"), QStringLiteral("ref 2"), QStringLiteral("ref 3")});
  v->addWidget(match_box_);
  auto* match = new QPushButton(QStringLiteral("Match this reference"), page);
  match->setObjectName(QStringLiteral("figureLabMatchThis"));
  connect(match, &QPushButton::clicked, this, &M4Panel::matchReference);
  v->addWidget(match);
  auto* hand = new QPushButton(QStringLiteral("Export handoff proposal"), page);
  hand->setObjectName(QStringLiteral("figureLabHandoff"));
  connect(hand, &QPushButton::clicked, this, &M4Panel::exportHandoff);
  v->addWidget(hand);
  blend_ = wrap(QStringLiteral("Blend: waiting."), page);
  blend_->setObjectName(QStringLiteral("figureLabBlendNote"));
  v->addWidget(blend_, 1);
  return page;
}

QWidget* M4Panel::build_look() {
  auto* page = new QWidget(this);
  auto* v = new QVBoxLayout(page);
  light_box_ = new QComboBox(page);
  light_box_->setObjectName(QStringLiteral("figureLabLight"));
  light_box_->addItems({QStringLiteral("default"), QStringLiteral("neutral flat"), QStringLiteral("top-down"),
                        QStringLiteral("rim"), QStringLiteral("cel")});
  connect(light_box_, &QComboBox::currentIndexChanged, this, [this](int i) {
    light_ = i;
    emit lightChanged(i);
    rebuild();
  });
  v->addWidget(light_box_);
  poster_box_ = new QCheckBox(QStringLiteral("Value posterize 2D"), page);
  poster_box_->setObjectName(QStringLiteral("figureLabPosterize"));
  connect(poster_box_, &QCheckBox::toggled, this, [this](bool on) {
    posterize_ = on;
    emit posterizeChanged(on);
    rebuild();
  });
  v->addWidget(poster_box_);
  wire_box_ = new QCheckBox(QStringLiteral("Wire span"), page);
  wire_box_->setObjectName(QStringLiteral("figureLabWire"));
  connect(wire_box_, &QCheckBox::toggled, this, [this](bool on) {
    wire_ = on;
    emit wireChanged(on);
    rebuild();
  });
  v->addWidget(wire_box_);
  yaw_slider_ = new QSlider(Qt::Horizontal, page);
  yaw_slider_->setObjectName(QStringLiteral("figureLabYaw"));
  yaw_slider_->setRange(0, 360);
  connect(yaw_slider_, &QSlider::valueChanged, this, [this](int v) {
    yaw_ = v;
    emit yawChanged(yaw_);
    rebuild();
  });
  v->addWidget(yaw_slider_);
  auto* plates = new QPushButton(QStringLiteral("Export turnaround plate"), page);
  plates->setObjectName(QStringLiteral("figureLabPlates"));
  connect(plates, &QPushButton::clicked, this, &M4Panel::exportPlates);
  v->addWidget(plates);
  look_ = wrap(QStringLiteral("Look: waiting."), page);
  look_->setObjectName(QStringLiteral("figureLabLook"));
  v->addWidget(look_, 1);
  return page;
}

QWidget* M4Panel::build_cast() {
  auto* page = new QWidget(this);
  auto* v = new QVBoxLayout(page);
  div_slider_ = new QSlider(Qt::Horizontal, page);
  div_slider_->setObjectName(QStringLiteral("figureLabHeightDiv"));
  div_slider_->setRange(0, 100);
  div_slider_->setValue(50);
  connect(div_slider_, &QSlider::valueChanged, this, [this](int v) {
    height_div_ = v / 100.0;
    rebuild();
  });
  v->addWidget(div_slider_);
  auto* man = new QPushButton(QStringLiteral("Place mannequin on empty cell"), page);
  man->setObjectName(QStringLiteral("figureLabMannequin"));
  connect(man, &QPushButton::clicked, this, &M4Panel::placeMannequin);
  v->addWidget(man);
  cast_ = wrap(QStringLiteral("Cast: waiting."), page);
  cast_->setObjectName(QStringLiteral("figureLabCast"));
  v->addWidget(cast_, 1);
  return page;
}

void M4Panel::setLive(const M4Live& live) {
  live_ = live;
  rebuild();
}

void M4Panel::setEmptyCell(const QString& x, const QString& y) {
  live_.empty_x = x;
  live_.empty_y = y;
  rebuild();
}

MeasuredSpans M4Panel::live_spans() const {
  MeasuredSpans s;
  const ViewReadings& r = live_.read3d.available ? live_.read3d : live_.read2d;
  if (live_.model_height) s.height = live_.model_height;
  else if (live_.targets.height_cm) s.height = live_.targets.height_cm;
  s.bust_w = span_units(r.bands[0], false);
  s.bust_d = span_units(r.bands[0], true);
  s.waist_w = span_units(r.bands[1], false);
  s.waist_d = span_units(r.bands[1], true);
  s.hip_w = span_units(r.bands[2], false);
  s.hip_d = span_units(r.bands[2], true);
  s.unit = live_.read3d.available ? "units" : "px";
  return s;
}

void M4Panel::rebuild() {
  const MeasuredSpans spans = live_spans();
  const ProxyBody proxy = build_proxy_body(spans, ProxyPose::Stand);
  QString proxy_text = QString::fromStdString(proxy.note);
  if (!proxy.mesh.empty()) {
    const ProxyBody hip = build_proxy_body(spans, ProxyPose::HipShift);
    const ProxyBody arms = build_proxy_body(spans, ProxyPose::ArmsOut);
    const BenchReport v2 = run_measure_bench_v2(proxy.mesh, hip.mesh, arms.mesh);
    proxy_text += QStringLiteral("\nBench v2 rows: %1, max abs error %2")
                      .arg(v2.rows.size())
                      .arg(v2.max_abs_error, 0, 'f', 4);
    proxy_text += QStringLiteral("\nBlender Surface Deform was not run; CPU cage is available.");
  }
  if (proxy_) proxy_->setText(proxy_text);
  if (proxy_view_ && !live_.model.isNull()) {
    proxy_view_->setPixmap(QPixmap::fromImage(live_.model.scaledToHeight(120, Qt::SmoothTransformation)));
  } else if (proxy_view_) {
    proxy_view_->setText(QStringLiteral("No model picture; proxy uses live measurements only."));
  }

  const double a = 1.0 - blend_b_;
  const BlendResult mix = blend_references(refs_, {a, blend_b_, 0.0}, {});
  QString blend_text = QString::fromStdString(mix.note);
  for (const std::string& m : mix.missing) blend_text += QStringLiteral("\n") + QString::fromStdString(m);
  if (mix.mixed.waist_w) {
    blend_text += QStringLiteral("\nMixed waist %1 %2")
                      .arg(*mix.mixed.waist_w, 0, 'f', 3)
                      .arg(QString::fromStdString(mix.mixed.unit));
  } else {
    blend_text += QStringLiteral("\nMixed waist not measured.");
  }
  if (blend_) blend_->setText(blend_text);

  // Three-quarter width is not taken from the front span. Without a measured three-quarter
  // span the held-out test stays closed.
  HeldOutAngle held_honest =
      held_out_angle(spans.waist_w, live_.has_side ? spans.waist_d : std::nullopt, std::nullopt);
  if (live_.has_model && live_.turnaround.size() > 3 && !live_.turnaround[3].isNull()) {
    held_honest.note = "three-quarter picture is present; three-quarter waist span is not measured";
  }

  PoseChain chain;  // canvas landmarks do not store the full chain
  const PoseGhost ghost = pose_corrected_ghost(chain);

  SpanGap gap;
  if (live_.has_model && spans.waist_w) {
    gap = wire_vs_texture(spans.waist_w, spans.waist_w, true);
    gap.note += "; texture span equals geometry on an opaque mesh";
  } else {
    gap = wire_vs_texture(std::nullopt, std::nullopt, live_.line_layer);
  }

  std::vector<std::string> loaded, unloaded;
  if (live_.has_model) loaded.push_back(live_.id.toStdString());
  for (const Subject& s : live_.subjects) {
    if (s.id == live_.id) continue;
    if (!s.models.isEmpty()) unloaded.push_back(s.id.toStdString());
  }
  const SyncedYaw yaw = synced_turntable(yaw_, loaded, unloaded);

  QString look_text;
  look_text += QStringLiteral("Light: %1\n").arg(light_box_ ? light_box_->currentText() : QStringLiteral("default"));
  look_text += QString::fromStdString(held_honest.note) + QLatin1Char('\n');
  look_text += QString::fromStdString(ghost.note) + QLatin1Char('\n');
  look_text += QString::fromStdString(gap.note) + QLatin1Char('\n');
  look_text += QString::fromStdString(yaw.note);
  if (posterize_ && !live_.concept_image.isNull()) {
    const QImage posted = posterize(live_.concept_image);
    look_text += QStringLiteral("\n2D value posterize is on (%1x%2).")
                     .arg(posted.width())
                     .arg(posted.height());
  }
  if (look_) look_->setText(look_text);

  std::vector<RippleFigure> cast;
  for (const Subject& s : live_.subjects) {
    RippleFigure f;
    f.id = s.id.toStdString();
    f.height_cm = s.targets.height_cm;
    cast.push_back(f);
  }
  const CastRipple ripple = cast_ripple(cast, live_.id.toStdString(), live_.profile.height_scale);
  std::optional<double> extra;
  if (live_.targets.height_cm) extra = *live_.targets.height_cm * (live_.profile.height_scale - 1.0);
  const HeightSplit split = spend_extra_height(extra, height_div_, std::nullopt);
  QString cast_text = QString::fromStdString(ripple.note) + QLatin1Char('\n');
  cast_text += QString::fromStdString(split.note);
  if (!live_.empty_x.isEmpty()) {
    const MannequinPlace man =
        empty_cell_mannequin(live_.empty_x.toStdString(), live_.empty_y.toStdString(), std::nullopt);
    cast_text += QLatin1Char('\n') + QString::fromStdString(man.note);
  }
  if (cast_) cast_->setText(cast_text);
  if (status_) {
    status_->setText(QStringLiteral("M4 live: %1. Missing marks stay missing. Cards are not written.")
                         .arg(live_.id.isEmpty() ? QStringLiteral("no subject") : live_.id));
  }
}

void M4Panel::captureReference(int slot) {
  if (slot < 0 || slot > 2) return;
  BlendRef ref;
  ref.id = live_.id.isEmpty() ? ("slot-" + std::to_string(slot + 1)) : live_.id.toStdString();
  ref.spans = live_spans();
  ref.captured = ref.spans.waist_w.has_value() || ref.spans.height.has_value();
  refs_[static_cast<std::size_t>(slot)] = ref;
  rebuild();
}

void M4Panel::applyBlend() {
  const BlendResult mix = blend_references(refs_, {1.0 - blend_b_, blend_b_, 0.0}, {});
  const MeasuredSpans live = live_spans();
  BlendRef mixed;
  mixed.id = "blend";
  mixed.spans = mix.mixed;
  mixed.captured = mix.mixed.waist_w.has_value() || mix.mixed.height.has_value();
  const MatchReference matched = match_this_reference(live_.profile, live, mixed);
  if (matched.applied) emit profileEdited(matched.profile);
  rebuild();
}

void M4Panel::matchReference() {
  const int slot = match_box_ ? match_box_->currentIndex() : 0;
  const MatchReference matched =
      match_this_reference(live_.profile, live_spans(), refs_[static_cast<std::size_t>(std::clamp(slot, 0, 2))]);
  if (matched.applied) emit profileEdited(matched.profile);
  if (blend_) blend_->setText(QString::fromStdString(matched.note));
}

void M4Panel::exportHandoff() {
  const HandoffCard card =
      proportion_handoff(live_.id.toStdString(), before_, live_.profile, live_spans(), live_spans());
  last_handoff_ = QString::fromStdString(card.note);
  emit saveHandoffProposal(QString::fromStdString(card.instructions));
  if (blend_) blend_->setText(QString::fromStdString(card.instructions));
}

void M4Panel::exportPlates() {
  if (!live_.has_model || live_.turnaround.empty()) {
    last_plate_dir_.clear();
    if (look_) look_->setText(QStringLiteral("Turnaround plate: no model loaded."));
    return;
  }
  const QString dir = host_temp_renders();
  QDir().mkpath(dir);
  const auto names = turnaround_plate_names();
  int written = 0;
  for (int i = 0; i < static_cast<int>(live_.turnaround.size()) && i < 5; ++i) {
    if (live_.turnaround[static_cast<std::size_t>(i)].isNull()) continue;
    const QString path = dir + QLatin1Char('/') + live_.id + QLatin1Char('-') +
                         QString::fromStdString(names[static_cast<std::size_t>(i)]) + QStringLiteral(".png");
    if (live_.turnaround[static_cast<std::size_t>(i)].save(path, "PNG")) ++written;
  }
  last_plate_dir_ = dir;
  if (look_) {
    look_->setText(QStringLiteral("Wrote %1 plate(s) under %2. Ticks stay a separate layer; missing angles were skipped.")
                       .arg(written)
                       .arg(dir));
  }
}

void M4Panel::placeMannequin() {
  if (live_.empty_x.isEmpty()) {
    if (cast_) cast_->setText(QStringLiteral("No empty cell selected."));
    return;
  }
  rebuild();
}

}  // namespace rp::dashboard::figure_lab
