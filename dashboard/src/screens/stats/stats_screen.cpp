#include "stats_screen.hpp"

#include <QFileDialog>
#include <QFileInfo>
#include <QGridLayout>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLinearGradient>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QRadialGradient>
#include <QScrollArea>
#include <QSignalBlocker>
#include <algorithm>
#include <cmath>

#include "core/json/json_lite.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
#include "net/api_client.hpp"
#endif

namespace rp::dashboard::stats {
namespace {

QColor to_qcolor(RgbColor c, int alpha = 255) {
  return QColor(static_cast<int>(c.r), static_cast<int>(c.g), static_cast<int>(c.b), alpha);
}

QColor swatch_at(const std::vector<RgbColor>& colors, size_t idx) {
  if (colors.empty()) return QColor();
  return to_qcolor(colors[std::min(idx, colors.size() - 1)]);
}

const char* accuracy_tone(double delta_e_cie76) {
  if (delta_e_cie76 <= 8.0) return "ok";
  if (delta_e_cie76 <= 18.0) return "warn";
  return "error";
}

const char* overall_accuracy_tone(double pct) {
  if (pct >= 78.0) return "ok";
  if (pct >= 52.0) return "warn";
  return "error";
}

}  // namespace

// ---------------------------------------------------------------------------
// ReferencePreviewWidget — Visual study canvas (no target hex or eyedropper)
// ---------------------------------------------------------------------------

ReferencePreviewWidget::ReferencePreviewWidget(QWidget* parent) : QWidget(parent) {
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  setMinimumSize(300, 220);
  set_study_pack(builtin_colour_study_packs().front());
}

void ReferencePreviewWidget::set_study_pack(const ColourStudyPack& pack) {
  has_custom_image_ = false;
  custom_image_ = QImage();
  scene_kind_ = pack.scene_kind;
  scene_colors_.clear();
  for (const auto& s : pack.swatches) scene_colors_.push_back(s.color);
  update();
}

void ReferencePreviewWidget::set_custom_image(const QImage& image) {
  custom_image_ = image;
  has_custom_image_ = !image.isNull();
  scene_kind_ = "custom";
  update();
}

QSize ReferencePreviewWidget::sizeHint() const { return {460, 280}; }
QSize ReferencePreviewWidget::minimumSizeHint() const { return {300, 210}; }

void ReferencePreviewWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setRenderHint(QPainter::SmoothPixmapTransform, true);

  const int rad = ui::theme_px(this, QStringLiteral("radius_md"));
  const QRectF outer = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);
  p.setPen(QPen(ui::theme_color(this, QStringLiteral("border_strong")), 1.0));
  p.setBrush(ui::theme_color(this, QStringLiteral("surface_alt")));
  p.drawRoundedRect(outer, rad, rad);

  const int pad = ui::theme_px(this, QStringLiteral("space_xs"));
  const QRectF inner = outer.adjusted(pad, pad, -pad, -pad);
  QPainterPath clip;
  clip.addRoundedRect(inner, std::max(0, rad - 2), std::max(0, rad - 2));
  p.save();
  p.setClipPath(clip);

  if (has_custom_image_ && !custom_image_.isNull()) {
    p.fillRect(inner, ui::theme_color(this, QStringLiteral("bg")));
    const QSize scaled = custom_image_.size().scaled(inner.size().toSize(), Qt::KeepAspectRatio);
    const QRectF target(inner.x() + (inner.width() - scaled.width()) * 0.5,
                        inner.y() + (inner.height() - scaled.height()) * 0.5,
                        scaled.width(), scaled.height());
    p.drawImage(target, custom_image_);
  } else if (scene_kind_ == "archway") {
    paint_archway(p, inner);
  } else if (scene_kind_ == "ridge") {
    paint_ridge(p, inner);
  } else if (scene_kind_ == "drapery") {
    paint_drapery(p, inner);
  } else if (scene_kind_ == "tidepool") {
    paint_tidepool(p, inner);
  } else {
    paint_courtyard(p, inner);
  }

  p.restore();
}

void ReferencePreviewWidget::paint_courtyard(QPainter& p, const QRectF& a) const {
  const QColor plum = swatch_at(scene_colors_, 0);
  const QColor sky = swatch_at(scene_colors_, 1);
  const QColor slate = swatch_at(scene_colors_, 2);
  const QColor moss = swatch_at(scene_colors_, 3);
  const QColor lantern = swatch_at(scene_colors_, 4);

  QLinearGradient sky_grad(a.topLeft(), a.bottomLeft());
  sky_grad.setColorAt(0.0, plum);
  sky_grad.setColorAt(0.65, sky);
  sky_grad.setColorAt(1.0, slate);
  p.fillRect(a, sky_grad);

  // Courtyard parapet & terrace floor
  const QRectF floor_rect(a.left(), a.top() + a.height() * 0.66, a.width(), a.height() * 0.34);
  p.fillRect(floor_rect, slate);
  p.fillRect(QRectF(a.left(), a.top() + a.height() * 0.63, a.width() * 0.48, a.height() * 0.08),
             moss);

  // Archway pillars in shadow
  p.setPen(Qt::NoPen);
  p.setBrush(plum);
  p.drawRect(QRectF(a.left() + a.width() * 0.06, a.top() + a.height() * 0.14,
                    a.width() * 0.16, a.height() * 0.60));
  p.drawRect(QRectF(a.left() + a.width() * 0.72, a.top() + a.height() * 0.10,
                    a.width() * 0.22, a.height() * 0.68));

  // Mossy coping band
  p.setBrush(moss);
  p.drawRoundedRect(QRectF(a.left() + a.width() * 0.44, a.top() + a.height() * 0.48,
                           a.width() * 0.28, a.height() * 0.20),
                    4.0, 4.0);

  // Warm lantern glow + bounce on terrace
  const QPointF center(a.left() + a.width() * 0.46, a.top() + a.height() * 0.38);
  QRadialGradient glow(center, a.width() * 0.34);
  QColor glow_mid = lantern;
  glow_mid.setAlpha(155);
  QColor glow_edge = lantern;
  glow_edge.setAlpha(0);
  glow.setColorAt(0.0, lantern);
  glow.setColorAt(0.35, glow_mid);
  glow.setColorAt(1.0, glow_edge);
  p.setBrush(glow);
  p.drawEllipse(center, a.width() * 0.34, a.width() * 0.34);

  p.setBrush(plum);
  p.drawRoundedRect(QRectF(center.x() - 10.0, center.y() - 14.0, 20.0, 28.0), 3.0, 3.0);
  p.setBrush(lantern);
  p.drawRoundedRect(QRectF(center.x() - 6.0, center.y() - 9.0, 12.0, 18.0), 2.0, 2.0);
}

void ReferencePreviewWidget::paint_archway(QPainter& p, const QRectF& a) const {
  const QColor umber = swatch_at(scene_colors_, 0);
  const QColor sky = swatch_at(scene_colors_, 1);
  const QColor terra = swatch_at(scene_colors_, 2);
  const QColor ochre = swatch_at(scene_colors_, 3);
  const QColor chalk = swatch_at(scene_colors_, 4);

  p.fillRect(a, sky);
  // Distant ochre wall bathed in sun
  p.setPen(Qt::NoPen);
  p.setBrush(ochre);
  p.drawRect(QRectF(a.left() + a.width() * 0.10, a.top() + a.height() * 0.14,
                    a.width() * 0.80, a.height() * 0.56));
  // Chalk sunlit cornice & rim
  p.setBrush(chalk);
  p.drawRect(QRectF(a.left() + a.width() * 0.10, a.top() + a.height() * 0.14,
                    a.width() * 0.80, a.height() * 0.08));
  p.drawRect(QRectF(a.left() + a.width() * 0.62, a.top() + a.height() * 0.22,
                    a.width() * 0.18, a.height() * 0.48));

  // Terracotta ground plane
  p.setBrush(terra);
  p.drawRect(QRectF(a.left(), a.top() + a.height() * 0.68, a.width(), a.height() * 0.32));

  // Deep umber arched recess
  QPainterPath arch;
  const QRectF arch_box(a.left() + a.width() * 0.24, a.top() + a.height() * 0.26,
                        a.width() * 0.30, a.height() * 0.44);
  arch.moveTo(arch_box.left(), arch_box.bottom());
  arch.lineTo(arch_box.left(), arch_box.top() + arch_box.height() * 0.38);
  arch.quadTo(arch_box.center().x(), arch_box.top() - arch_box.height() * 0.18,
              arch_box.right(), arch_box.top() + arch_box.height() * 0.38);
  arch.lineTo(arch_box.right(), arch_box.bottom());
  arch.closeSubpath();
  p.setBrush(umber);
  p.drawPath(arch);

  // Cool sky bounce on left inner jamb
  p.setBrush(sky);
  p.drawRect(QRectF(arch_box.left(), arch_box.top() + arch_box.height() * 0.38,
                    arch_box.width() * 0.16, arch_box.height() * 0.62));
}

void ReferencePreviewWidget::paint_ridge(QPainter& p, const QRectF& a) const {
  const QColor pine = swatch_at(scene_colors_, 0);
  const QColor slate = swatch_at(scene_colors_, 1);
  const QColor mist = swatch_at(scene_colors_, 2);
  const QColor sage = swatch_at(scene_colors_, 3);
  const QColor copper = swatch_at(scene_colors_, 4);

  QLinearGradient sky(a.topLeft(), a.bottomLeft());
  sky.setColorAt(0.0, mist);
  sky.setColorAt(0.6, sage);
  sky.setColorAt(1.0, slate);
  p.fillRect(a, sky);

  // Copper sun disc + rim glow
  p.setPen(Qt::NoPen);
  const QPointF sun(a.left() + a.width() * 0.72, a.top() + a.height() * 0.26);
  p.setBrush(copper);
  p.drawEllipse(sun, a.height() * 0.11, a.height() * 0.11);

  // Distant slate ridge
  QPainterPath back_ridge;
  back_ridge.moveTo(a.left(), a.bottom());
  back_ridge.lineTo(a.left(), a.top() + a.height() * 0.50);
  back_ridge.lineTo(a.left() + a.width() * 0.28, a.top() + a.height() * 0.34);
  back_ridge.lineTo(a.left() + a.width() * 0.58, a.top() + a.height() * 0.52);
  back_ridge.lineTo(a.left() + a.width() * 0.84, a.top() + a.height() * 0.38);
  back_ridge.lineTo(a.right(), a.top() + a.height() * 0.48);
  back_ridge.lineTo(a.right(), a.bottom());
  back_ridge.closeSubpath();
  p.setBrush(slate);
  p.drawPath(back_ridge);

  // Lichen sage mid meadow band
  QPainterPath mid_slope;
  mid_slope.moveTo(a.left(), a.bottom());
  mid_slope.lineTo(a.left(), a.top() + a.height() * 0.65);
  mid_slope.lineTo(a.left() + a.width() * 0.46, a.top() + a.height() * 0.55);
  mid_slope.lineTo(a.right(), a.top() + a.height() * 0.66);
  mid_slope.lineTo(a.right(), a.bottom());
  mid_slope.closeSubpath();
  p.setBrush(sage);
  p.drawPath(mid_slope);

  // Foreground deep pine silhouettes + copper rim edge
  QPainterPath fg;
  fg.moveTo(a.left(), a.bottom());
  fg.lineTo(a.left(), a.top() + a.height() * 0.72);
  fg.lineTo(a.left() + a.width() * 0.36, a.top() + a.height() * 0.82);
  fg.lineTo(a.left() + a.width() * 0.74, a.top() + a.height() * 0.68);
  fg.lineTo(a.right(), a.top() + a.height() * 0.78);
  fg.lineTo(a.right(), a.bottom());
  fg.closeSubpath();
  p.setBrush(pine);
  p.drawPath(fg);
}

void ReferencePreviewWidget::paint_drapery(QPainter& p, const QRectF& a) const {
  const QColor oxblood = swatch_at(scene_colors_, 0);
  const QColor steel = swatch_at(scene_colors_, 1);
  const QColor carmine = swatch_at(scene_colors_, 2);
  const QColor rose = swatch_at(scene_colors_, 3);
  const QColor ivory = swatch_at(scene_colors_, 4);

  p.fillRect(a, steel);
  p.setPen(Qt::NoPen);

  // Steel pedestal
  p.setBrush(oxblood);
  p.drawRect(QRectF(a.left(), a.top() + a.height() * 0.76, a.width(), a.height() * 0.24));

  // Layered silk folds across canvas
  for (int i = 0; i < 4; ++i) {
    const double x0 = a.left() + a.width() * (0.14 + 0.19 * i);
    const double w = a.width() * 0.21;
    QLinearGradient fold_grad(QPointF(x0, a.top()), QPointF(x0 + w, a.top()));
    fold_grad.setColorAt(0.0, oxblood);
    fold_grad.setColorAt(0.45, carmine);
    fold_grad.setColorAt(0.75, rose);
    fold_grad.setColorAt(1.0, oxblood);
    p.setBrush(fold_grad);
    p.drawRoundedRect(QRectF(x0, a.top() + a.height() * 0.10, w, a.height() * 0.74), 10.0, 10.0);
  }

  // Ivory specular silk catchlight on central sphere/orb
  const QRectF orb(a.left() + a.width() * 0.54, a.top() + a.height() * 0.34,
                   a.height() * 0.42, a.height() * 0.42);
  QRadialGradient orb_grad(orb.center() - QPointF(orb.width() * 0.18, orb.height() * 0.18),
                           orb.width() * 0.65);
  orb_grad.setColorAt(0.0, ivory);
  orb_grad.setColorAt(0.35, steel);
  orb_grad.setColorAt(1.0, oxblood);
  p.setBrush(orb_grad);
  p.drawEllipse(orb);
}

void ReferencePreviewWidget::paint_tidepool(QPainter& p, const QRectF& a) const {
  const QColor abyss = swatch_at(scene_colors_, 0);
  const QColor basalt = swatch_at(scene_colors_, 1);
  const QColor cyan = swatch_at(scene_colors_, 2);
  const QColor foam = swatch_at(scene_colors_, 3);
  const QColor moon = swatch_at(scene_colors_, 4);

  QLinearGradient depth(a.topLeft(), a.bottomLeft());
  depth.setColorAt(0.0, basalt);
  depth.setColorAt(0.45, abyss);
  depth.setColorAt(1.0, abyss);
  p.fillRect(a, depth);

  p.setPen(Qt::NoPen);
  // Moonbeam in upper right
  const QPointF moon_pt(a.left() + a.width() * 0.78, a.top() + a.height() * 0.22);
  p.setBrush(moon);
  p.drawEllipse(moon_pt, a.height() * 0.10, a.height() * 0.10);

  // Bioluminescent pool basin
  const QRectF pool(a.left() + a.width() * 0.16, a.top() + a.height() * 0.48,
                    a.width() * 0.68, a.height() * 0.38);
  QRadialGradient pool_grad(pool.center(), pool.width() * 0.52);
  pool_grad.setColorAt(0.0, foam);
  pool_grad.setColorAt(0.45, cyan);
  pool_grad.setColorAt(1.0, abyss);
  p.setBrush(pool_grad);
  p.drawEllipse(pool);

  // Wet basalt rocks framing pool
  p.setBrush(basalt);
  p.drawRoundedRect(QRectF(a.left() + a.width() * 0.04, a.top() + a.height() * 0.44,
                           a.width() * 0.22, a.height() * 0.44),
                    12.0, 12.0);
  p.drawRoundedRect(QRectF(a.left() + a.width() * 0.74, a.top() + a.height() * 0.50,
                           a.width() * 0.22, a.height() * 0.40),
                    12.0, 12.0);

  // Moonbeam shimmer on water
  p.setBrush(moon);
  p.drawRoundedRect(QRectF(pool.center().x() - a.width() * 0.06,
                           pool.center().y() - a.height() * 0.02,
                           a.width() * 0.14, a.height() * 0.03),
                    2.0, 2.0);
}

// ---------------------------------------------------------------------------
// SwatchRackWidget — 5 interactive user-mixed swatch cards
// ---------------------------------------------------------------------------

SwatchRackWidget::SwatchRackWidget(QWidget* parent) : QWidget(parent) {
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Fixed);
  setMinimumHeight(104);
  setCursor(Qt::PointingHandCursor);
}

void SwatchRackWidget::set_state(const std::vector<RgbColor>& user_swatches,
                                 const std::vector<std::string>& roles,
                                 int active_index,
                                 bool locked) {
  user_swatches_ = user_swatches;
  roles_ = roles;
  active_index_ = active_index;
  locked_ = locked;
  update();
}

QSize SwatchRackWidget::sizeHint() const { return {500, 110}; }
QSize SwatchRackWidget::minimumSizeHint() const { return {340, 100}; }

QRectF SwatchRackWidget::card_rect(int index, int count) const {
  const int gap = ui::theme_px(this, QStringLiteral("space_sm"));
  const double total_w = static_cast<double>(width());
  const double card_w = (total_w - static_cast<double>(gap) * (count - 1)) / count;
  return QRectF(index * (card_w + gap), 2.0, card_w, static_cast<double>(height()) - 4.0);
}

void SwatchRackWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);

  const int count = static_cast<int>(user_swatches_.size());
  if (count <= 0) return;

  const int rad = ui::theme_px(this, QStringLiteral("radius_sm"));
  const int pad = ui::theme_px(this, QStringLiteral("space_xs"));
  const int focus_w = std::max(2, ui::theme_px(this, QStringLiteral("focus_width")));
  const QColor surface = ui::theme_color(this, QStringLiteral("surface"));
  const QColor border = ui::theme_color(this, QStringLiteral("border"));
  const QColor accent = ui::theme_color(this, QStringLiteral("accent"));
  const QColor text = ui::theme_color(this, QStringLiteral("text"));
  const QColor muted = ui::theme_color(this, QStringLiteral("muted"));

  const QFont micro_font = ui::theme_font(this, QStringLiteral("fs_micro"));
  p.setFont(micro_font);
  const int caption_h = QFontMetrics(micro_font).height() + pad;

  for (int i = 0; i < count; ++i) {
    const QRectF card = card_rect(i, count);
    const bool is_active = (i == active_index_);

    p.setPen(QPen(is_active ? accent : border, is_active ? static_cast<double>(focus_w) : 1.0));
    p.setBrush(surface);
    p.drawRoundedRect(card, rad, rad);

    const QRectF swatch_box =
        card.adjusted(pad, pad, -pad, -(caption_h + pad));
    p.setPen(QPen(border, 1.0));
    p.setBrush(to_qcolor(user_swatches_[static_cast<size_t>(i)]));
    p.drawRoundedRect(swatch_box, std::max(2, rad - 2), std::max(2, rad - 2));

    // Slot badge pill in upper-left corner
    QColor pill_bg = surface;
    pill_bg.setAlpha(220);
    const QRectF pill(swatch_box.left() + 4.0, swatch_box.top() + 4.0, 18.0, 16.0);
    p.setPen(Qt::NoPen);
    p.setBrush(pill_bg);
    p.drawRoundedRect(pill, 4.0, 4.0);
    p.setPen(text);
    p.drawText(pill, Qt::AlignCenter, QString::number(i + 1));

    const QRectF label_rect(card.left() + pad, card.bottom() - caption_h,
                            card.width() - 2.0 * pad, caption_h - 2.0);
    p.setPen(is_active ? text : muted);
    const QString role = i < static_cast<int>(roles_.size())
                             ? QString::fromStdString(roles_[static_cast<size_t>(i)])
                             : QString::number(i + 1);
    const QString elided = QFontMetrics(micro_font).elidedText(
        role, Qt::ElideRight, static_cast<int>(label_rect.width()));
    p.drawText(label_rect, Qt::AlignCenter, elided);
  }
}

void SwatchRackWidget::mousePressEvent(QMouseEvent* event) {
  const int count = static_cast<int>(user_swatches_.size());
  for (int i = 0; i < count; ++i) {
    if (card_rect(i, count).contains(event->position())) {
      emit slot_selected(i);
      return;
    }
  }
  QWidget::mousePressEvent(event);
}

// ---------------------------------------------------------------------------
// ComparisonRevealWidget — Sealed until lock, then ΔE + Eye-Bias Diagnostics
// ---------------------------------------------------------------------------

ComparisonRevealWidget::ComparisonRevealWidget(QWidget* parent) : QWidget(parent) {
  setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  setMinimumSize(360, 236);
}

void ComparisonRevealWidget::set_locked_state(bool locked,
                                              const std::optional<StudyEvaluation>& eval) {
  locked_ = locked;
  eval_ = eval;
  update();
}

QSize ComparisonRevealWidget::sizeHint() const { return {520, 260}; }
QSize ComparisonRevealWidget::minimumSizeHint() const { return {360, 232}; }

void ComparisonRevealWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing, true);

  const int rad = ui::theme_px(this, QStringLiteral("radius_md"));
  const int pad = ui::theme_px(this, QStringLiteral("space_md"));
  const int gap = ui::theme_px(this, QStringLiteral("space_sm"));
  const QRectF panel = QRectF(rect()).adjusted(1.0, 1.0, -1.0, -1.0);

  const QColor surface = ui::theme_color(this, QStringLiteral("surface"));
  const QColor surface_alt = ui::theme_color(this, QStringLiteral("surface_alt"));
  const QColor border = ui::theme_color(this, QStringLiteral("border"));
  const QColor border_strong = ui::theme_color(this, QStringLiteral("border_strong"));
  const QColor text = ui::theme_color(this, QStringLiteral("text"));
  const QColor text_sec = ui::theme_color(this, QStringLiteral("text_secondary"));
  const QColor muted = ui::theme_color(this, QStringLiteral("muted"));
  const QColor info = ui::theme_color(this, QStringLiteral("info"));
  const QColor info_bg = ui::theme_color(this, QStringLiteral("info_bg"));

  p.setPen(QPen(border_strong, 1.0));
  p.setBrush(surface);
  p.drawRoundedRect(panel, rad, rad);

  if (!locked_ || !eval_.has_value()) {
    const QRectF inner = panel.adjusted(pad * 2.0, pad * 1.5, -pad * 2.0, -pad * 1.5);
    const QFont title_font = ui::theme_font(this, QStringLiteral("fs_body"));
    const QFont body_font = ui::theme_font(this, QStringLiteral("fs_small"));
    const QFont badge_font = ui::theme_font(this, QStringLiteral("fs_micro"));

    p.setFont(badge_font);
    const QString badge_txt = QStringLiteral("BLIND MIXING · TARGET SEALED");
    const int badge_w = QFontMetrics(badge_font).horizontalAdvance(badge_txt) + pad * 2;
    const QRectF badge_rect(inner.center().x() - badge_w * 0.5, inner.top() + gap,
                            badge_w, 22.0);
    p.setPen(QPen(info, 1.0));
    p.setBrush(info_bg);
    p.drawRoundedRect(badge_rect, 4.0, 4.0);
    p.drawText(badge_rect, Qt::AlignCenter, badge_txt);

    p.setFont(title_font);
    p.setPen(text);
    const QRectF title_rect(inner.left(), badge_rect.bottom() + gap * 1.5,
                            inner.width(), 24.0);
    p.drawText(title_rect, Qt::AlignCenter,
               QStringLiteral("Reference Palette Hidden Until Lock"));

    p.setFont(body_font);
    p.setPen(muted);
    const QRectF hint_rect(inner.left(), title_rect.bottom() + gap,
                           inner.width(), inner.bottom() - title_rect.bottom() - gap);
    p.drawText(hint_rect, Qt::AlignHCenter | Qt::AlignTop | Qt::TextWordWrap,
               QStringLiteral("Inspect the reference canvas and dial in all 5 swatches by eye "
                              "using the HSV / RGB controls above. Click Lock Study & Compare "
                              "to reveal the true swatches, CIE76 / OKLab ΔE, and directional "
                              "eye-bias diagnostics."));
    return;
  }

  const StudyEvaluation& ev = *eval_;
  const QRectF inner = panel.adjusted(pad, pad, -pad, -pad);

  // 1. Top summary banner
  const QFont body_font = ui::theme_font(this, QStringLiteral("fs_small"));
  const QFont micro_font = ui::theme_font(this, QStringLiteral("fs_micro"));
  const QString tone_key = QString::fromLatin1(overall_accuracy_tone(ev.overall_accuracy_pct));
  const QColor acc_fg = ui::theme_color(this, tone_key);
  const QColor acc_bg = ui::theme_color(this, tone_key + QStringLiteral("_bg"));

  const QString acc_txt = QStringLiteral("%1% Accuracy").arg(ev.overall_accuracy_pct, 0, 'f', 1);
  p.setFont(body_font);
  const int pill_w = QFontMetrics(body_font).horizontalAdvance(acc_txt) + pad * 2;
  const QRectF acc_pill(inner.left(), inner.top(), pill_w, 24.0);
  p.setPen(QPen(acc_fg, 1.0));
  p.setBrush(acc_bg);
  p.drawRoundedRect(acc_pill, 4.0, 4.0);
  p.drawText(acc_pill, Qt::AlignCenter, acc_txt);

  const QString metrics_txt = QStringLiteral("Mean ΔE76 %1  ·  Max %2  ·  OKLab ΔE %3")
                                  .arg(ev.mean_delta_e_cie76, 0, 'f', 1)
                                  .arg(ev.max_delta_e_cie76, 0, 'f', 1)
                                  .arg(ev.mean_delta_e_oklab, 0, 'f', 1);
  p.setPen(text);
  const QRectF metrics_rect(acc_pill.right() + gap, inner.top(),
                            inner.width() - pill_w - gap, 24.0);
  p.drawText(metrics_rect, Qt::AlignVCenter | Qt::AlignLeft,
             QFontMetrics(body_font).elidedText(metrics_txt, Qt::ElideRight,
                                                static_cast<int>(metrics_rect.width())));

  // 2. 5-column side-by-side Target vs Yours swatch comparison
  const int bias_section_h = 74;
  const double cards_top = acc_pill.bottom() + gap;
  const double cards_h = std::max(90.0, inner.bottom() - cards_top - bias_section_h - gap);
  const int count = static_cast<int>(ev.swatches.size());
  if (count > 0) {
    const double card_w = (inner.width() - gap * (count - 1)) / count;
    const int small_rad = ui::theme_px(this, QStringLiteral("radius_sm"));
    p.setFont(micro_font);
    const int line_h = QFontMetrics(micro_font).height() + 2;

    for (int i = 0; i < count; ++i) {
      const SwatchDelta& sd = ev.swatches[static_cast<size_t>(i)];
      const QRectF c_rect(inner.left() + i * (card_w + gap), cards_top, card_w, cards_h);
      p.setPen(QPen(border, 1.0));
      p.setBrush(surface_alt);
      p.drawRoundedRect(c_rect, small_rad, small_rad);

      const QRectF box = c_rect.adjusted(4.0, 4.0, -4.0, -(line_h * 2 + 8.0));
      const double half_h = std::max(16.0, box.height() * 0.5 - 1.0);
      const QRectF target_rect(box.left(), box.top(), box.width(), half_h);
      const QRectF user_rect(box.left(), box.top() + half_h + 2.0, box.width(), half_h);

      p.setPen(Qt::NoPen);
      p.setBrush(to_qcolor(sd.target_rgb));
      p.drawRoundedRect(target_rect, 2.0, 2.0);
      p.setBrush(to_qcolor(sd.user_rgb));
      p.drawRoundedRect(user_rect, 2.0, 2.0);

      // Tag pills ("REF" and "MIX") backed by surface for universal legibility
      QColor tag_bg = surface;
      tag_bg.setAlpha(215);
      p.setBrush(tag_bg);
      const QRectF t_tag(target_rect.left() + 3.0, target_rect.top() + 3.0, 26.0, 14.0);
      const QRectF y_tag(user_rect.left() + 3.0, user_rect.top() + 3.0, 26.0, 14.0);
      p.drawRoundedRect(t_tag, 2.0, 2.0);
      p.drawRoundedRect(y_tag, 2.0, 2.0);
      p.setPen(text);
      p.drawText(t_tag, Qt::AlignCenter, QStringLiteral("REF"));
      p.drawText(y_tag, Qt::AlignCenter, QStringLiteral("MIX"));

      // Hex readout pill on right side of target/user bars
      const QString t_hex = QString::fromStdString(format_hex(sd.target_rgb));
      const QString y_hex = QString::fromStdString(format_hex(sd.user_rgb));
      const int hw = QFontMetrics(micro_font).horizontalAdvance(t_hex) + 6;
      if (target_rect.width() >= hw + 33) {
        const QRectF th_rect(target_rect.right() - hw - 3.0, target_rect.top() + 3.0, hw, 14.0);
        const QRectF yh_rect(user_rect.right() - hw - 3.0, user_rect.top() + 3.0, hw, 14.0);
        p.setPen(Qt::NoPen);
        p.setBrush(tag_bg);
        p.drawRoundedRect(th_rect, 2.0, 2.0);
        p.drawRoundedRect(yh_rect, 2.0, 2.0);
        p.setPen(text);
        p.drawText(th_rect, Qt::AlignCenter, t_hex);
        p.drawText(yh_rect, Qt::AlignCenter, y_hex);
      }

      // Per-swatch ΔE + ΔH/ΔS/ΔL footer
      const QString sw_tone = QString::fromLatin1(accuracy_tone(sd.delta_e_cie76));
      p.setPen(ui::theme_color(this, sw_tone));
      const QRectF de_rect(c_rect.left() + 4.0, box.bottom() + 3.0, c_rect.width() - 8.0, line_h);
      p.drawText(de_rect, Qt::AlignCenter,
                 QStringLiteral("ΔE %1 · OK %2")
                     .arg(sd.delta_e_cie76, 0, 'f', 1)
                     .arg(sd.delta_e_oklab, 0, 'f', 1));

      p.setPen(muted);
      const QRectF sub_rect(c_rect.left() + 4.0, de_rect.bottom(), c_rect.width() - 8.0, line_h);
      const QString sub_txt =
          sd.hue_meaningful
              ? QStringLiteral("H%1° S%2 L%3")
                    .arg(sd.hue_shift_deg >= 0 ? QStringLiteral("+%1").arg(sd.hue_shift_deg, 0, 'f', 0)
                                               : QString::number(sd.hue_shift_deg, 'f', 0))
                    .arg(sd.chroma_delta >= 0 ? QStringLiteral("+%1").arg(sd.chroma_delta, 0, 'f', 0)
                                              : QString::number(sd.chroma_delta, 'f', 0))
                    .arg(sd.value_delta >= 0 ? QStringLiteral("+%1").arg(sd.value_delta, 0, 'f', 0)
                                             : QString::number(sd.value_delta, 'f', 0))
              : QStringLiteral("S%1 L%2")
                    .arg(sd.chroma_delta >= 0 ? QStringLiteral("+%1").arg(sd.chroma_delta, 0, 'f', 0)
                                              : QString::number(sd.chroma_delta, 'f', 0))
                    .arg(sd.value_delta >= 0 ? QStringLiteral("+%1").arg(sd.value_delta, 0, 'f', 0)
                                             : QString::number(sd.value_delta, 'f', 0));
      p.drawText(sub_rect, Qt::AlignCenter,
                 QFontMetrics(micro_font).elidedText(sub_txt, Qt::ElideRight,
                                                     static_cast<int>(sub_rect.width())));
    }
  }

  // 3. Directional Eye-Bias Vector Bars
  const double bias_top = cards_top + cards_h + gap;
  p.setFont(micro_font);
  p.setPen(text_sec);
  p.drawText(QRectF(inner.left(), bias_top, inner.width(), 16.0), Qt::AlignVCenter | Qt::AlignLeft,
             QStringLiteral("Eye Bias: ") + QString::fromStdString(ev.bias_summary));

  struct BiasRow {
    QString label;
    double value;
    double max_abs;
    QString formatted;
  };
  const BiasRow rows[3] = {
      {QStringLiteral("Hue Shift"), ev.hue_bias_meaningful ? ev.mean_hue_shift_deg : 0.0, 45.0,
       ev.hue_bias_meaningful
           ? QStringLiteral("%1%2°").arg(ev.mean_hue_shift_deg >= 0 ? "+" : "")
                 .arg(ev.mean_hue_shift_deg, 0, 'f', 1)
           : QStringLiteral("achromatic")},
      {QStringLiteral("Sat / Chroma"), ev.mean_chroma_delta, 50.0,
       QStringLiteral("%1%2%").arg(ev.mean_chroma_delta >= 0 ? "+" : "")
           .arg(ev.mean_chroma_delta, 0, 'f', 1)},
      {QStringLiteral("Lightness"), ev.mean_value_delta, 50.0,
       QStringLiteral("%1%2%").arg(ev.mean_value_delta >= 0 ? "+" : "")
           .arg(ev.mean_value_delta, 0, 'f', 1)},
  };

  const double row_h = 16.0;
  const double label_w = 82.0;
  const double val_w = 68.0;
  const double bar_x = inner.left() + label_w;
  const double bar_w = std::max(60.0, inner.width() - label_w - val_w - gap * 2);
  const QColor accent = ui::theme_color(this, QStringLiteral("accent"));
  const QColor warn = ui::theme_color(this, QStringLiteral("warn"));

  for (int r = 0; r < 3; ++r) {
    const double y = bias_top + 18.0 + r * (row_h + 2.0);
    p.setPen(muted);
    p.drawText(QRectF(inner.left(), y, label_w - 4.0, row_h),
               Qt::AlignVCenter | Qt::AlignLeft, rows[r].label);

    const QRectF track(bar_x, y + 3.0, bar_w, row_h - 6.0);
    p.setPen(QPen(border, 1.0));
    p.setBrush(surface_alt);
    p.drawRoundedRect(track, 3.0, 3.0);

    const double mid_x = track.center().x();
    const double norm = std::clamp(rows[r].value / rows[r].max_abs, -1.0, 1.0);
    const double fill_w = std::abs(norm) * (track.width() * 0.5);
    if (fill_w >= 1.0) {
      const QRectF fill(norm >= 0 ? mid_x : mid_x - fill_w, track.top() + 1.0,
                        fill_w, track.height() - 2.0);
      p.setPen(Qt::NoPen);
      p.setBrush(std::abs(norm) > 0.25 ? warn : accent);
      p.drawRoundedRect(fill, 2.0, 2.0);
    }

    p.setPen(QPen(border_strong, 1.5));
    p.drawLine(QPointF(mid_x, track.top() - 1.0), QPointF(mid_x, track.bottom() + 1.0));

    p.setPen(text);
    p.drawText(QRectF(track.right() + gap, y, val_w, row_h),
               Qt::AlignVCenter | Qt::AlignRight, rows[r].formatted);
  }
}

// ---------------------------------------------------------------------------
// ColourStudyPanel — Complete HITL Palette Study Workspace
// ---------------------------------------------------------------------------

ColourStudyPanel::ColourStudyPanel(QWidget* parent) : QWidget(parent) {
  build_ui();
  select_pack(0);
}

void ColourStudyPanel::build_ui() {
  auto* outer = new QVBoxLayout(this);
  ui::theme_gaps(this, outer, "space_sm", {"0"});

  // Top action toolbar
  auto* toolbar = new QHBoxLayout();
  ui::theme_gaps(this, toolbar, "space_sm", {"0"});

  auto* study_lbl = new QLabel(QStringLiteral("Study:"), this);
  ui::set_label_tone(study_lbl, "secondary");
  toolbar->addWidget(study_lbl);

  study_combo_ = new QComboBox(this);
  for (const auto& pack : builtin_colour_study_packs()) {
    study_combo_->addItem(QString::fromStdString(pack.title), QString::fromStdString(pack.id));
  }
  toolbar->addWidget(study_combo_);

  load_image_btn_ = new QPushButton(QStringLiteral("Load Image…"), this);
  toolbar->addWidget(load_image_btn_);

  status_chip_ = new QLabel(QStringLiteral("Blind Mixing"), this);
  ui::set_chip_tone(status_chip_, "info");
  toolbar->addWidget(status_chip_);

  toolbar->addStretch();

  reset_btn_ = new QPushButton(QStringLiteral("New Blind Round"), this);
  toolbar->addWidget(reset_btn_);

  lock_btn_ = new QPushButton(QStringLiteral("Lock Study && Compare"), this);
  toolbar->addWidget(lock_btn_);
  outer->addLayout(toolbar);

  // Scrollable responsive workspace for 1280x800 and 1920x1080
  auto* scroll = new QScrollArea(this);
  scroll->setWidgetResizable(true);
  scroll->setFrameShape(QFrame::NoFrame);
  auto* body = new QWidget(scroll);
  auto* body_layout = new QVBoxLayout(body);
  ui::theme_gaps(this, body_layout, "space_sm", {"0"});

  auto* splitter = new QSplitter(Qt::Horizontal, body);
  splitter->setChildrenCollapsible(false);

  // Left column: Visual reference canvas + Study History
  auto* left_col = new QWidget(splitter);
  auto* left_layout = new QVBoxLayout(left_col);
  ui::theme_gaps(this, left_layout, "space_sm", {"0", "0", "space_sm", "0"});

  auto* ref_hdr = new QLabel(QStringLiteral("Reference Study (Inspect by Eye)"), left_col);
  ui::set_text_role(ref_hdr, "section");
  left_layout->addWidget(ref_hdr);

  subtitle_label_ = new QLabel(left_col);
  subtitle_label_->setWordWrap(true);
  ui::set_caption(subtitle_label_, "muted");
  left_layout->addWidget(subtitle_label_);

  preview_widget_ = new ReferencePreviewWidget(left_col);
  left_layout->addWidget(preview_widget_, 3);

  auto* hist_row = new QHBoxLayout();
  ui::theme_gaps(this, hist_row, "space_sm", {"0"});
  auto* hist_hdr = new QLabel(QStringLiteral("Study History"), left_col);
  ui::set_text_role(hist_hdr, "section");
  hist_row->addWidget(hist_hdr);
  hist_row->addStretch();
  history_summary_ = new QLabel(QStringLiteral("0 locked rounds"), left_col);
  ui::set_caption(history_summary_, "muted");
  hist_row->addWidget(history_summary_);
  left_layout->addLayout(hist_row);

  history_table_ = new QTableWidget(0, 4, left_col);
  history_table_->setHorizontalHeaderLabels(
      {QStringLiteral("#"), QStringLiteral("Study"), QStringLiteral("Acc"), QStringLiteral("ΔE76 / Bias")});
  history_table_->verticalHeader()->setVisible(false);
  history_table_->setEditTriggers(QAbstractItemView::NoEditTriggers);
  history_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
  history_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  history_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::Interactive);
  history_table_->setColumnWidth(1, 130);
  history_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  history_table_->horizontalHeader()->setStretchLastSection(true);
  history_table_->setMinimumHeight(140);
  left_layout->addWidget(history_table_, 2);

  // Right column: User Swatches -> Manual HSV/RGB Mixer -> Target Comparison
  auto* right_col = new QWidget(splitter);
  auto* right_layout = new QVBoxLayout(right_col);
  ui::theme_gaps(this, right_layout, "space_sm", {"space_sm", "0", "0", "0"});

  auto* rack_hdr_row = new QHBoxLayout();
  ui::theme_gaps(this, rack_hdr_row, "space_sm", {"0"});
  auto* rack_hdr = new QLabel(QStringLiteral("1. Your 5 Mixed Swatches"), right_col);
  ui::set_text_role(rack_hdr, "section");
  rack_hdr_row->addWidget(rack_hdr);
  rack_hdr_row->addStretch();
  reset_slot_btn_ = new QPushButton(QStringLiteral("Reset Slot"), right_col);
  rack_hdr_row->addWidget(reset_slot_btn_);
  right_layout->addLayout(rack_hdr_row);

  swatch_rack_ = new SwatchRackWidget(right_col);
  right_layout->addWidget(swatch_rack_);

  auto* mix_hdr = new QLabel(QStringLiteral("2. Manual HSV / RGB Mixer"), right_col);
  ui::set_text_role(mix_hdr, "section");
  right_layout->addWidget(mix_hdr);

  active_readout_ = new QLabel(right_col);
  ui::set_caption(active_readout_, "secondary");
  right_layout->addWidget(active_readout_);

  // Side-by-side HSV and RGB slider grids
  auto* sliders_grid = new QGridLayout();
  ui::theme_grid_gaps(this, sliders_grid, "space_md", "space_xs");

  auto make_channel = [&](int row, int col_offset, const QString& name, int min_v, int max_v,
                          QSlider** out_slider, QSpinBox** out_spin) {
    auto* lbl = new QLabel(name, right_col);
    ui::set_label_tone(lbl, "muted");
    auto* slider = new QSlider(Qt::Horizontal, right_col);
    slider->setRange(min_v, max_v);
    auto* spin = new QSpinBox(right_col);
    spin->setRange(min_v, max_v);
    sliders_grid->addWidget(lbl, row, col_offset);
    sliders_grid->addWidget(slider, row, col_offset + 1);
    sliders_grid->addWidget(spin, row, col_offset + 2);
    *out_slider = slider;
    *out_spin = spin;
  };

  make_channel(0, 0, QStringLiteral("H°"), 0, 359, &h_slider_, &h_spin_);
  make_channel(1, 0, QStringLiteral("S%"), 0, 100, &s_slider_, &s_spin_);
  make_channel(2, 0, QStringLiteral("V%"), 0, 100, &v_slider_, &v_spin_);

  make_channel(0, 3, QStringLiteral("R"), 0, 255, &r_slider_, &r_spin_);
  make_channel(1, 3, QStringLiteral("G"), 0, 255, &g_slider_, &g_spin_);
  make_channel(2, 3, QStringLiteral("B"), 0, 255, &b_slider_, &b_spin_);
  sliders_grid->setColumnStretch(1, 1);
  sliders_grid->setColumnStretch(4, 1);
  right_layout->addLayout(sliders_grid);

  auto* cmp_hdr = new QLabel(QStringLiteral("3. Target Comparison & Eye-Bias Reveal"), right_col);
  ui::set_text_role(cmp_hdr, "section");
  right_layout->addWidget(cmp_hdr);

  comparison_widget_ = new ComparisonRevealWidget(right_col);
  right_layout->addWidget(comparison_widget_, 1);

  splitter->addWidget(left_col);
  splitter->addWidget(right_col);
  splitter->setStretchFactor(0, 42);
  splitter->setStretchFactor(1, 58);

  body_layout->addWidget(splitter);
  scroll->setWidget(body);
  outer->addWidget(scroll, 1);

  // Wiring
  connect(study_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this,
          [this](int idx) {
            const auto& packs = builtin_colour_study_packs();
            if (idx >= 0 && idx < static_cast<int>(packs.size())) {
              select_pack(idx);
            }
          });
  connect(load_image_btn_, &QPushButton::clicked, this, [this] { open_image_dialog(); });
  connect(lock_btn_, &QPushButton::clicked, this, [this] { lock_study(); });
  connect(reset_btn_, &QPushButton::clicked, this, [this] { reset_round(); });
  connect(reset_slot_btn_, &QPushButton::clicked, this, [this] { reset_active_slot(); });
  connect(swatch_rack_, &SwatchRackWidget::slot_selected, this,
          [this](int idx) { select_slot(idx); });

  auto wire_hsv = [&](QSlider* sl, QSpinBox* sp) {
    connect(sl, &QSlider::valueChanged, this, [this, sp](int val) {
      {
        const QSignalBlocker block(sp);
        sp->setValue(val);
      }
      on_hsv_changed();
    });
    connect(sp, QOverload<int>::of(&QSpinBox::valueChanged), this, [this, sl](int val) {
      {
        const QSignalBlocker block(sl);
        sl->setValue(val);
      }
      on_hsv_changed();
    });
  };
  wire_hsv(h_slider_, h_spin_);
  wire_hsv(s_slider_, s_spin_);
  wire_hsv(v_slider_, v_spin_);

  auto wire_rgb = [&](QSlider* sl, QSpinBox* sp) {
    connect(sl, &QSlider::valueChanged, this, [this, sp](int val) {
      {
        const QSignalBlocker block(sp);
        sp->setValue(val);
      }
      on_rgb_changed();
    });
    connect(sp, QOverload<int>::of(&QSpinBox::valueChanged), this, [this, sl](int val) {
      {
        const QSignalBlocker block(sl);
        sl->setValue(val);
      }
      on_rgb_changed();
    });
  };
  wire_rgb(r_slider_, r_spin_);
  wire_rgb(g_slider_, g_spin_);
  wire_rgb(b_slider_, b_spin_);
}

void ColourStudyPanel::select_pack(int pack_index) {
  const auto& packs = builtin_colour_study_packs();
  if (pack_index < 0 || pack_index >= static_cast<int>(packs.size())) return;

  {
    const QSignalBlocker block(study_combo_);
    // Remove temporary "Custom: ..." entry if present at the end.
    while (study_combo_->count() > static_cast<int>(packs.size())) {
      study_combo_->removeItem(study_combo_->count() - 1);
    }
    study_combo_->setCurrentIndex(pack_index);
  }

  const ColourStudyPack& pack = packs[static_cast<size_t>(pack_index)];
  session_.load_pack(pack);
  preview_widget_->set_study_pack(pack);
  active_slot_ = 0;
  sync_sliders_from_active_swatch();
  refresh_view();
}

void ColourStudyPanel::open_image_dialog() {
  const QString path = QFileDialog::getOpenFileName(
      this, QStringLiteral("Open Reference Image for Colour Study"), QString(),
      QStringLiteral("Images (*.png *.jpg *.jpeg *.webp *.bmp)"));
  if (path.isEmpty()) return;
  load_image_file(path);
}

bool ColourStudyPanel::load_image_file(const QString& file_path) {
  QImage img(file_path);
  if (img.isNull()) return false;
  return load_image_from_qimage(img, QFileInfo(file_path).fileName());
}

bool ColourStudyPanel::load_image_from_qimage(const QImage& image, const QString& title) {
  if (image.isNull()) return false;
  const QImage rgba = image.convertToFormat(QImage::Format_RGBA8888);
  const QImage sampled =
      (rgba.width() > 64 || rgba.height() > 64)
          ? rgba.scaled(64, 64, Qt::KeepAspectRatio, Qt::SmoothTransformation)
          : rgba;

  std::vector<RgbColor> pixels;
  pixels.reserve(static_cast<size_t>(sampled.width() * sampled.height()));
  for (int y = 0; y < sampled.height(); ++y) {
    const uchar* line = sampled.constScanLine(y);
    for (int x = 0; x < sampled.width(); ++x) {
      const int idx = x * 4;
      if (line[idx + 3] < 128) continue;
      pixels.push_back({line[idx], line[idx + 1], line[idx + 2]});
    }
  }

  // Extract 5 representative target swatches in memory ONLY (hidden until lock!).
  const auto extracted = extract_palette_kmeans(pixels, kColourStudySwatches);
  const QString clean_title = title.isEmpty() ? QStringLiteral("Custom Image") : title;
  session_.load_custom_study(clean_title.toStdString(), extracted);
  preview_widget_->set_custom_image(image);

  {
    const QSignalBlocker block(study_combo_);
    const int builtin_count = static_cast<int>(builtin_colour_study_packs().size());
    while (study_combo_->count() > builtin_count) {
      study_combo_->removeItem(study_combo_->count() - 1);
    }
    study_combo_->addItem(QStringLiteral("Image: %1").arg(clean_title), QStringLiteral("custom"));
    study_combo_->setCurrentIndex(study_combo_->count() - 1);
  }

  active_slot_ = 0;
  sync_sliders_from_active_swatch();
  refresh_view();
  return true;
}

void ColourStudyPanel::select_slot(int index) {
  if (index < 0 || index >= session_.swatch_count()) return;
  active_slot_ = index;
  sync_sliders_from_active_swatch();
  refresh_view();
}

void ColourStudyPanel::set_active_hsv(int h, int s, int v) {
  if (session_.is_locked()) return;
  const int hc = std::clamp(h, 0, 359);
  const int sc = std::clamp(s, 0, 100);
  const int vc = std::clamp(v, 0, 100);
  {
    const QSignalBlocker b1(h_slider_), b2(s_slider_), b3(v_slider_),
        b4(h_spin_), b5(s_spin_), b6(v_spin_);
    h_slider_->setValue(hc);
    h_spin_->setValue(hc);
    s_slider_->setValue(sc);
    s_spin_->setValue(sc);
    v_slider_->setValue(vc);
    v_spin_->setValue(vc);
  }
  on_hsv_changed();
}

void ColourStudyPanel::set_active_rgb(int r, int g, int b) {
  if (session_.is_locked()) return;
  const int rc = std::clamp(r, 0, 255);
  const int gc = std::clamp(g, 0, 255);
  const int bc = std::clamp(b, 0, 255);
  {
    const QSignalBlocker b1(r_slider_), b2(g_slider_), b3(b_slider_),
        b4(r_spin_), b5(g_spin_), b6(b_spin_);
    r_slider_->setValue(rc);
    r_spin_->setValue(rc);
    g_slider_->setValue(gc);
    g_spin_->setValue(gc);
    b_slider_->setValue(bc);
    b_spin_->setValue(bc);
  }
  on_rgb_changed();
}

void ColourStudyPanel::reset_active_slot() {
  if (session_.is_locked()) return;
  apply_user_rgb_to_active(RgbColor{128, 128, 128});
  sync_sliders_from_active_swatch();
  refresh_view();
}

void ColourStudyPanel::lock_study() {
  if (session_.is_locked()) return;
  session_.lock_and_evaluate();
  refresh_view();
  refresh_history_table();
}

void ColourStudyPanel::reset_round() {
  session_.reset_attempt();
  sync_sliders_from_active_swatch();
  refresh_view();
}

void ColourStudyPanel::on_hsv_changed() {
  if (session_.is_locked()) return;
  const RgbColor rgb = hsv_to_rgb({static_cast<double>(h_spin_->value()),
                                   static_cast<double>(s_spin_->value()),
                                   static_cast<double>(v_spin_->value())});
  {
    const QSignalBlocker b1(r_slider_), b2(g_slider_), b3(b_slider_),
        b4(r_spin_), b5(g_spin_), b6(b_spin_);
    r_slider_->setValue(rgb.r);
    r_spin_->setValue(rgb.r);
    g_slider_->setValue(rgb.g);
    g_spin_->setValue(rgb.g);
    b_slider_->setValue(rgb.b);
    b_spin_->setValue(rgb.b);
  }
  apply_user_rgb_to_active(rgb);
  refresh_view();
}

void ColourStudyPanel::on_rgb_changed() {
  if (session_.is_locked()) return;
  const RgbColor rgb{static_cast<uint8_t>(r_spin_->value()),
                     static_cast<uint8_t>(g_spin_->value()),
                     static_cast<uint8_t>(b_spin_->value())};
  const HsvColor hsv = rgb_to_hsv(rgb);
  {
    const QSignalBlocker b1(h_slider_), b2(s_slider_), b3(v_slider_),
        b4(h_spin_), b5(s_spin_), b6(v_spin_);
    const int h_i = static_cast<int>(std::llround(hsv.h)) % 360;
    const int s_i = static_cast<int>(std::llround(hsv.s));
    const int v_i = static_cast<int>(std::llround(hsv.v));
    h_slider_->setValue(h_i);
    h_spin_->setValue(h_i);
    s_slider_->setValue(s_i);
    s_spin_->setValue(s_i);
    v_slider_->setValue(v_i);
    v_spin_->setValue(v_i);
  }
  apply_user_rgb_to_active(rgb);
  refresh_view();
}

void ColourStudyPanel::apply_user_rgb_to_active(RgbColor rgb) {
  session_.set_user_swatch(active_slot_, rgb);
}

void ColourStudyPanel::sync_sliders_from_active_swatch() {
  const auto& user = session_.user_swatches();
  if (active_slot_ < 0 || active_slot_ >= static_cast<int>(user.size())) return;
  const RgbColor rgb = user[static_cast<size_t>(active_slot_)];
  const HsvColor hsv = rgb_to_hsv(rgb);

  const QSignalBlocker b1(h_slider_), b2(s_slider_), b3(v_slider_),
      b4(h_spin_), b5(s_spin_), b6(v_spin_),
      b7(r_slider_), b8(g_slider_), b9(b_slider_),
      b10(r_spin_), b11(g_spin_), b12(b_spin_);
  const int h_i = static_cast<int>(std::llround(hsv.h)) % 360;
  const int s_i = static_cast<int>(std::llround(hsv.s));
  const int v_i = static_cast<int>(std::llround(hsv.v));
  h_slider_->setValue(h_i);
  h_spin_->setValue(h_i);
  s_slider_->setValue(s_i);
  s_spin_->setValue(s_i);
  v_slider_->setValue(v_i);
  v_spin_->setValue(v_i);
  r_slider_->setValue(rgb.r);
  r_spin_->setValue(rgb.r);
  g_slider_->setValue(rgb.g);
  g_spin_->setValue(rgb.g);
  b_slider_->setValue(rgb.b);
  b_spin_->setValue(rgb.b);
}

void ColourStudyPanel::refresh_view() {
  const bool locked = session_.is_locked();
  const auto roles = session_.swatch_roles();

  subtitle_label_->setText(QString::fromStdString(session_.study_subtitle()));
  swatch_rack_->set_state(session_.user_swatches(), roles, active_slot_, locked);
  comparison_widget_->set_locked_state(locked, session_.evaluation());

  lock_btn_->setEnabled(!locked);
  reset_slot_btn_->setEnabled(!locked);
  const bool mixer_enabled = !locked;
  h_slider_->setEnabled(mixer_enabled);
  s_slider_->setEnabled(mixer_enabled);
  v_slider_->setEnabled(mixer_enabled);
  h_spin_->setEnabled(mixer_enabled);
  s_spin_->setEnabled(mixer_enabled);
  v_spin_->setEnabled(mixer_enabled);
  r_slider_->setEnabled(mixer_enabled);
  g_slider_->setEnabled(mixer_enabled);
  b_slider_->setEnabled(mixer_enabled);
  r_spin_->setEnabled(mixer_enabled);
  g_spin_->setEnabled(mixer_enabled);
  b_spin_->setEnabled(mixer_enabled);

  if (locked) {
    status_chip_->setText(QStringLiteral("Locked & Compared"));
    ui::set_chip_tone(status_chip_, "ok");
  } else {
    status_chip_->setText(QStringLiteral("Blind Mixing"));
    ui::set_chip_tone(status_chip_, "info");
  }

  // Strictly display ONLY the user's own mixed slot values here (never target values!).
  if (active_slot_ >= 0 && active_slot_ < static_cast<int>(session_.user_swatches().size())) {
    const RgbColor u = session_.user_swatches()[static_cast<size_t>(active_slot_)];
    const HsvColor hsv = rgb_to_hsv(u);
    const QString role = active_slot_ < static_cast<int>(roles.size())
                             ? QString::fromStdString(roles[static_cast<size_t>(active_slot_)])
                             : QString::number(active_slot_ + 1);
    active_readout_->setText(
        QStringLiteral("Active: %1  ·  Your Mix: HSV %2° %3% %4%  ·  RGB %5, %6, %7")
            .arg(role)
            .arg(static_cast<int>(std::llround(hsv.h)) % 360)
            .arg(static_cast<int>(std::llround(hsv.s)))
            .arg(static_cast<int>(std::llround(hsv.v)))
            .arg(u.r)
            .arg(u.g)
            .arg(u.b));
  }
}

void ColourStudyPanel::refresh_history_table() {
  const auto& hist = session_.history();
  history_table_->setRowCount(static_cast<int>(hist.size()));

  double acc_sum = 0.0;
  for (int i = 0; i < static_cast<int>(hist.size()); ++i) {
    const auto& entry = hist[static_cast<size_t>(i)];
    acc_sum += entry.overall_accuracy_pct;

    auto* round_item = new QTableWidgetItem(QString::number(entry.round_number));
    auto* study_item = new QTableWidgetItem(QString::fromStdString(entry.study_title));
    auto* acc_item =
        new QTableWidgetItem(QStringLiteral("%1%").arg(entry.overall_accuracy_pct, 0, 'f', 1));
    auto* detail_item = new QTableWidgetItem(
        QStringLiteral("ΔE %1 · %2")
            .arg(entry.mean_delta_e_cie76, 0, 'f', 1)
            .arg(QString::fromStdString(entry.bias_summary)));

    const char* tone = overall_accuracy_tone(entry.overall_accuracy_pct);
    ui::set_item_tone(history_table_, acc_item, tone);
    ui::set_item_tint(history_table_, acc_item, tone);

    history_table_->setItem(i, 0, round_item);
    history_table_->setItem(i, 1, study_item);
    history_table_->setItem(i, 2, acc_item);
    history_table_->setItem(i, 3, detail_item);
  }
  if (!hist.empty()) {
    history_table_->scrollToBottom();
    const double avg = acc_sum / static_cast<double>(hist.size());
    history_summary_->setText(
        QStringLiteral("%1 round%2 · Avg %3%")
            .arg(hist.size())
            .arg(hist.size() == 1 ? "" : "s")
            .arg(avg, 0, 'f', 1));
  } else {
    history_summary_->setText(QStringLiteral("0 locked rounds"));
  }
}

// ---------------------------------------------------------------------------
// StatsWidget — Tabbed container: Colour Study + Telemetry
// ---------------------------------------------------------------------------

StatsWidget::StatsWidget(QWidget* parent) : QWidget(parent) { build_ui(); }

void StatsWidget::build_ui() {
  auto* layout = new QVBoxLayout(this);
  ui::theme_gaps(this, layout, "space_sm", {"space_md"});

  tabs_ = new QTabWidget(this);
  colour_study_ = new ColourStudyPanel(tabs_);
  tabs_->addTab(colour_study_, QStringLiteral("Colour Study"));
  tabs_->addTab(build_telemetry_tab(), QStringLiteral("Telemetry"));
  layout->addWidget(tabs_);
}

QWidget* StatsWidget::build_telemetry_tab() {
  auto* page = new QWidget(tabs_);
  auto* layout = new QVBoxLayout(page);
  ui::theme_gaps(this, layout, "space_sm", {"space_sm"});

  status_strip_ = new rp::dashboard::common::ScreenStatusStrip(page);
  layout->addWidget(status_strip_);
  connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
          [this] { reload(); });
  auto* top = new QHBoxLayout();
  auto* reload_btn = new QPushButton(QStringLiteral("Reload /stats"), page);
  connect(reload_btn, &QPushButton::clicked, this, [this] { reload(); });
  top->addWidget(reload_btn);
  top->addStretch();
  layout->addLayout(top);

  error_label_ = new QLabel(page);
  layout->addWidget(error_label_);
  summary_ = new QLabel(page);
  summary_->setWordWrap(true);
  layout->addWidget(summary_);

  auto add_table = [&](const QString& title, QTableWidget** out) {
    auto* label = new QLabel(title, page);
    layout->addWidget(label);
    *out = new QTableWidget(0, 2, page);
    (*out)->setHorizontalHeaderLabels({QStringLiteral("Label"), QStringLiteral("Count")});
    (*out)->horizontalHeader()->setStretchLastSection(true);
    layout->addWidget(*out);
  };
  add_table(QStringLiteral("Cards"), &cards_table_);
  add_table(QStringLiteral("Allure bands"), &bands_table_);

  encounters_table_ = new QTableWidget(0, 4, page);
  encounters_table_->setHorizontalHeaderLabels(
      {QStringLiteral("Encounter"), QStringLiteral("Wins"), QStringLiteral("Losses"),
       QStringLiteral("Win rate")});
  encounters_table_->horizontalHeader()->setStretchLastSection(true);
  layout->addWidget(new QLabel(QStringLiteral("Encounters"), page));
  layout->addWidget(encounters_table_);

  layout->addWidget(new QLabel(QStringLiteral("Ingest telemetry (POST /stats/ingest)"), page));
  ingest_text_ = new QLineEdit(page);
  ingest_text_->setPlaceholderText(QStringLiteral("pasted JSONL line(s) — optional"));
  ingest_path_ = new QLineEdit(page);
  ingest_path_->setPlaceholderText(QStringLiteral("or local .jsonl path — optional"));
  auto* ingest_btn = new QPushButton(QStringLiteral("Ingest"), page);
  ingest_message_ = new QLabel(page);
  layout->addWidget(ingest_text_);
  layout->addWidget(ingest_path_);
  layout->addWidget(ingest_btn);
  layout->addWidget(ingest_message_);
  connect(ingest_btn, &QPushButton::clicked, this, [this] {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
    if (!api_) return;
    const auto payload = build_ingest_payload(ingest_text_->text().toStdString(),
                                              ingest_path_->text().toStdString());
    const QJsonObject obj = QJsonDocument::fromJson(
                                QString::fromStdString(json_lite::dump(payload)).toUtf8())
                                .object();
    api_->post_json("/stats/ingest", obj, [this](const ApiResponse& resp) {
      if (!resp.ok) {
        ingest_message_->setText(QStringLiteral("ingest failed: ") + resp.error);
        return;
      }
      ingest_message_->setText(QStringLiteral("Telemetry ingested."));
      reload();
    });
#endif
  });
  return page;
}

void StatsWidget::set_api(ApiClient* api) { api_ = api; }

void StatsWidget::reload() {
#if defined(RP_DASHBOARD_HAS_API_CLIENT) && RP_DASHBOARD_HAS_API_CLIENT
  if (!api_) return;
  status_strip_->set_loading(QStringLiteral("Loading stats…"));
  ++in_flight_;
  api_->get_json("/stats", [this](const ApiResponse& resp) {
    if (!resp.ok) {
      in_flight_ = 0;
      status_strip_->set_error(resp.error.isEmpty()
                                   ? QStringLiteral("Cannot reach the control server")
                                   : resp.error);
      error_label_->setText(QStringLiteral("stats failed: ") + resp.error);
      return;
    }
    json_lite::Value root;
    if (!json_lite::parse(resp.json.toJson(QJsonDocument::Compact).toStdString(), root)) {
      error_label_->setText(QStringLiteral("stats: invalid JSON"));
      return;
    }
    StatsReport report;
    if (!parse_stats_report(root, report)) {
      error_label_->setText(QStringLiteral("stats: unexpected shape"));
      return;
    }
    if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
    set_report(report);
    if (report.runs == 0 && report.events == 0) {
      status_strip_->set_empty(
          QStringLiteral("No telemetry yet"),
          QStringLiteral("Ingest JSONL with \"just stats-ingest\" or wait for a playtest run."));
    }
  });
#endif
}

void StatsWidget::set_report(const StatsReport& report) {
  report_ = report;
  loaded_ = true;
  render();
}

void StatsWidget::render() {
  if (!loaded_) return;
  summary_->setText(
      QString::fromStdString(std::to_string(report_.runs) + " runs · " +
                             std::to_string(report_.wins) + "W / " +
                             std::to_string(report_.losses) + "L · " +
                             std::to_string(report_.fights) + " fights · win rate " +
                             format_win_rate(report_.win_rate) + " · " +
                             std::to_string(report_.events) + " events (" +
                             std::to_string(report_.rejected_lines) + " rejected) · source " +
                             report_.source));
  auto fill = [](QTableWidget* table, const std::vector<std::pair<QString, QString>>& rows) {
    table->setRowCount(static_cast<int>(rows.size()));
    for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
      table->setItem(i, 0, new QTableWidgetItem(rows[i].first));
      table->setItem(i, 1, new QTableWidgetItem(rows[i].second));
    }
  };
  std::vector<std::pair<QString, QString>> cards;
  for (const auto& c : report_.cards) {
    cards.emplace_back(QString::fromStdString(c.id), QString::number(c.count));
  }
  fill(cards_table_, cards);
  std::vector<std::pair<QString, QString>> bands;
  for (const auto& b : report_.bands) {
    bands.emplace_back(QStringLiteral("band ") + QString::number(b.band),
                       QString::number(b.count));
  }
  fill(bands_table_, bands);
  encounters_table_->setRowCount(static_cast<int>(report_.encounters.size()));
  for (int i = 0; i < static_cast<int>(report_.encounters.size()); ++i) {
    const auto& e = report_.encounters[i];
    encounters_table_->setItem(i, 0, new QTableWidgetItem(QString::fromStdString(e.id)));
    encounters_table_->setItem(i, 1, new QTableWidgetItem(QString::number(e.wins)));
    encounters_table_->setItem(i, 2, new QTableWidgetItem(QString::number(e.losses)));
    encounters_table_->setItem(
        i, 3,
        new QTableWidgetItem(QString::fromStdString(format_encounter_rate(e.wins, e.losses))));
  }
}

StatsScreen::StatsScreen(QWidget* parent) { widget_ = new StatsWidget(parent); }

rp::dashboard::ScreenDescriptor StatsScreen::descriptor() const {
  return {"stats", "Stats", "Command & Telemetry",
          "Colour Study eye-mixing lab and local telemetry report"};
}

void StatsScreen::attach(const rp::dashboard::ScreenContext& ctx) {
  ctx_ = ctx;
  widget_->set_api(ctx.api);
}

void StatsScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
  if (auto it = request.params.find("tab"); it != request.params.end()) {
    if (it->second == "telemetry") {
      widget_->tabs()->setCurrentIndex(1);
    } else if (it->second == "colour" || it->second == "color") {
      widget_->tabs()->setCurrentIndex(0);
    }
  }
  widget_->reload();
}

}  // namespace rp::dashboard::stats
