#include "inspect_screen.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>

#include "ui/theme/theme_colors.hpp"

namespace rp::dashboard::inspect {

namespace {

void draw_pill_badge(QPainter& p, const QWidget* widget, const QString& text, const QPoint& anchor,
                     bool align_right = false) {
    if (text.isEmpty()) return;
    p.save();
    QFont font = p.font();
    font.setBold(true);
    font.setPointSize(std::max(9, font.pointSize()));
    p.setFont(font);
    const QFontMetrics fm(font);
    const QSize text_sz = fm.size(Qt::TextSingleLine, text);
    const int pad_x = 8;
    const int pad_y = 4;
    const int w = text_sz.width() + pad_x * 2;
    const int h = text_sz.height() + pad_y * 2;
    const int x = align_right ? (anchor.x() - w) : anchor.x();
    const QRect box(x, anchor.y(), w, h);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(ui::theme_color(widget, QStringLiteral("surface")));
    p.setPen(QPen(ui::theme_color(widget, QStringLiteral("border_strong")), 1));
    p.drawRoundedRect(box, 5, 5);
    p.setPen(ui::theme_color(widget, QStringLiteral("text")));
    p.drawText(box, Qt::AlignCenter, text);
    p.restore();
}

void draw_centered_notice(QPainter& p, const QWidget* widget, const QRect& box, const QString& text) {
    if (text.isEmpty()) return;
    p.save();
    QFont font = p.font();
    font.setBold(true);
    p.setFont(font);
    const QFontMetrics fm(font);
    const QSize text_sz = fm.size(Qt::TextSingleLine, text);
    const int w = text_sz.width() + 24;
    const int h = text_sz.height() + 14;
    const QRect pill(box.center().x() - w / 2, box.center().y() - h / 2, w, h);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.setBrush(ui::theme_color(widget, QStringLiteral("surface")));
    p.setPen(QPen(ui::theme_color(widget, QStringLiteral("accent")), 1));
    p.drawRoundedRect(pill, 6, 6);
    p.setPen(ui::theme_color(widget, QStringLiteral("text")));
    p.drawText(pill, Qt::AlignCenter, text);
    p.restore();
}

}  // namespace

InspectCanvasWidget::InspectCanvasWidget(QWidget* parent) : QWidget(parent) {
    pool_.setMaxThreadCount(1);
    setFocusPolicy(Qt::StrongFocus);
    setAccessibleName(tr("Image comparison"));
    setMouseTracking(true);
    setMinimumSize(320, 240);
    ui::follow_theme(this, QStringLiteral("inspectCanvasTheme"), [this] { update(); });
}

Img InspectCanvasWidget::to_core_img(const QImage& qimg) {
    if (qimg.isNull()) return {};
    const QImage rgba = qimg.convertToFormat(QImage::Format_RGBA8888);
    Img out;
    out.width = rgba.width();
    out.height = rgba.height();
    out.data.resize(static_cast<size_t>(out.width) * static_cast<size_t>(out.height) * 4);
    for (int y = 0; y < out.height; ++y) {
        std::memcpy(out.data.data() + static_cast<size_t>(y) * static_cast<size_t>(out.width) * 4,
                    rgba.constScanLine(y),
                    static_cast<size_t>(out.width) * 4);
    }
    return out;
}

QImage InspectCanvasWidget::from_core_img(const Img& img) {
    if (img.width <= 0 || img.height <= 0 || img.data.empty()) return {};
    QImage out(img.width, img.height, QImage::Format_RGBA8888);
    for (int y = 0; y < img.height; ++y) {
        std::memcpy(out.scanLine(y),
                    img.data.data() + static_cast<size_t>(y) * static_cast<size_t>(img.width) * 4,
                    static_cast<size_t>(img.width) * 4);
    }
    return out;
}

void InspectCanvasWidget::set_images(const QImage& a, const QImage& b) {
    img_a_ = a;
    img_b_ = b;
    metrics_.reset();
    core_a_ = {};
    core_b_fit_ = {};
    img_b_aligned_ = a.isNull() || a.size() == b.size() ? b : QImage{};
    diff_img_ = {};
    edges_img_ = {};
    recompute_derived();
    fit_to_viewport();
    update();
}

void InspectCanvasWidget::set_mode(Mode mode) {
    const int old_panels = panel_count(mode_);
    mode_ = mode;
    if (mode_ != Mode::Swipe) {
        dragging_swipe_ = false;
        unsetCursor();
    }
    if (!view_initialized_ || panel_count(mode_) != old_panels) {
        fit_to_viewport();
    }
    update();
}

void InspectCanvasWidget::set_swipe_ratio(double ratio) {
    const double clamped = std::clamp(ratio, 0.0, 1.0);
    if (std::fabs(clamped - swipe_ratio_) < 1e-6) return;
    swipe_ratio_ = clamped;
    emit swipe_ratio_changed(swipe_ratio_);
    update();
}

void InspectCanvasWidget::set_diff_gain(double gain) {
    diff_gain_ = std::clamp(gain, 1.0, 16.0);
    recompute_derived();
    update();
}

void InspectCanvasWidget::set_diff_style(DiffStyle style) {
    diff_style_ = style;
    recompute_derived();
    update();
}

void InspectCanvasWidget::set_diff_underlay(bool enabled) {
    diff_underlay_ = enabled;
    recompute_derived();
    update();
}

void InspectCanvasWidget::set_edge_style(EdgeStyle style) {
    edge_style_ = style;
    recompute_derived();
    update();
}

void InspectCanvasWidget::set_blink_show_b(bool show_b) {
    if (blink_show_b_ == show_b) return;
    blink_show_b_ = show_b;
    emit blink_toggled(blink_show_b_);
    if (mode_ == Mode::Blink) update();
}

void InspectCanvasWidget::set_blink_paused(bool paused) {
    blink_paused_ = paused;
    if (mode_ == Mode::Blink) update();
}

void InspectCanvasWidget::fit_to_viewport() {
    const int iw = !img_a_.isNull() ? img_a_.width() : img_b_.width();
    const int ih = !img_a_.isNull() ? img_a_.height() : img_b_.height();
    if (iw <= 0 || ih <= 0) return;
    const double vw = (panel_count(mode_) == 2) ? (width() * 0.5) : static_cast<double>(width());
    view_ = fit_view(std::max(1.0, vw), std::max(1.0, static_cast<double>(height())), iw, ih);
    view_initialized_ = true;
    update();
}

void InspectCanvasWidget::zoom_actual() {
    const int iw = !img_a_.isNull() ? img_a_.width() : img_b_.width();
    const int ih = !img_a_.isNull() ? img_a_.height() : img_b_.height();
    if (iw <= 0 || ih <= 0) return;
    const double vw = (panel_count(mode_) == 2) ? (width() * 0.5) : static_cast<double>(width());
    view_ = actual_view(std::max(1.0, vw), std::max(1.0, static_cast<double>(height())), iw, ih);
    view_initialized_ = true;
    update();
}

void InspectCanvasWidget::toggle_blink() {
    blink_show_b_ = !blink_show_b_;
    emit blink_toggled(blink_show_b_);
    if (mode_ == Mode::Blink) update();
}

namespace {
int median_luma(const Img& image) {
    std::array<size_t, 256> histogram{};
    for (size_t i = 0; i + 3 < image.data.size(); i += 4)
        ++histogram[qGray(image.data[i], image.data[i + 1], image.data[i + 2])];
    size_t count = 0;
    for (int i = 0; i < 256; ++i)
        if ((count += histogram[i]) > image.data.size() / 8) return i;
    return 0;
}
}  // namespace

void InspectCanvasWidget::recompute_derived() {
    pool_.clear();
    const auto epoch = ++epoch_;
    if (img_a_.isNull() && img_b_.isNull()) {
        emit metrics_updated(tr("Load A and B to compare."));
        return;
    }
    const bool fitted = !img_a_.isNull() && !img_b_.isNull() && img_a_.size() != img_b_.size();
    const auto alignment = fitted ? tr("B fitted to A (nearest neighbour)") : tr("Native pixels");
    emit metrics_updated(alignment + tr(" · computing…"));
    pool_.start([this, epoch, fitted, alignment, a = img_a_, b = img_b_, gain = diff_gain_,
                 style = diff_style_, underlay = diff_underlay_, edges = edge_style_] {
        auto left = to_core_img(a);
        auto right = to_core_img(b);
        if (fitted) right = fit_to_size(right, left.width, left.height);
        auto aligned = fitted ? from_core_img(right) : b;
        auto edge = from_core_img(compose_edges(left, right, edges));
        DiffMetrics m{};
        QImage diff;
        const bool pair = !a.isNull() && !b.isNull() && diff_metrics(left, right, m);
        auto summary = alignment;
        if (pair) {
            summary += tr(" · MAE %1 · PSNR %2 dB · SSIM %3 · GMSD %4 · ΔE %5 · Changed %6% · Median luma %7 / %8")
                .arg(m.mae, 0, 'f', 2).arg(m.psnr, 0, 'f', 2).arg(m.ssim, 0, 'f', 4)
                .arg(m.gmsd, 0, 'f', 4).arg(m.delta_e, 0, 'f', 2).arg(m.changed_pct, 0, 'f', 2)
                .arg(median_luma(left)).arg(median_luma(right));
            diff = from_core_img(compose_diff(left, right, gain, style, underlay));
        } else summary += tr(" · load both images for metrics");
        QMetaObject::invokeMethod(this, [this, epoch, aligned, diff, edge, pair, m, summary,
                                        left = std::move(left), right = std::move(right)] () mutable {
            if (epoch != epoch_) return;
            core_a_ = std::move(left);
            core_b_fit_ = std::move(right);
            img_b_aligned_ = aligned;
            diff_img_ = diff;
            edges_img_ = edge;
            if (pair) metrics_ = m;
            emit metrics_updated(summary);
            update();
        }, Qt::QueuedConnection);
    });
}

void InspectCanvasWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    const QColor canvas_bg = ui::theme_color(this, QStringLiteral("surface_alt"));
    const QColor surface = ui::theme_color(this, QStringLiteral("surface"));
    const QColor border = ui::theme_color(this, QStringLiteral("border"));
    const QColor border_strong = ui::theme_color(this, QStringLiteral("border_strong"));
    const QColor accent = ui::theme_color(this, QStringLiteral("accent"));
    const QColor text_color = ui::theme_color(this, QStringLiteral("text"));
    p.fillRect(rect(), canvas_bg);

    auto draw_in_rect = [&](const QImage& img, const QRect& box, const QRect& clip_box, double opacity = 1.0) {
        if (clip_box.isEmpty()) return;
        p.save();
        p.setClipRect(clip_box, Qt::IntersectClip);
        p.setOpacity(opacity);
        if (!img.isNull()) {
            const QRectF dst(box.left() + view_.x, box.top() + view_.y,
                             img.width() * view_.zoom, img.height() * view_.zoom);
            p.drawImage(dst, img);
        }
        p.restore();
    };

    if (mode_ == Mode::Side) {
        const int half = width() / 2;
        const QRect left_box(0, 0, half, height());
        const QRect right_box(half, 0, width() - half, height());
        draw_in_rect(img_a_, left_box, left_box);
        if (img_a_.isNull()) draw_centered_notice(p, this, left_box, "No image (A)");
        draw_in_rect(img_b_aligned_, right_box, right_box);
        if (img_b_aligned_.isNull()) draw_centered_notice(p, this, right_box, "No image (B)");
        p.setPen(QPen(border_strong, 1));
        p.drawLine(half, 0, half, height());
        draw_pill_badge(p, this, "A", QPoint(10, 10));
        draw_pill_badge(p, this, "B", QPoint(half + 10, 10));
    } else if (mode_ == Mode::Swipe) {
        const int split_x = swipe_split_x();
        const QRect left_clip(0, 0, split_x, height());
        const QRect right_clip(split_x, 0, width() - split_x, height());
        draw_in_rect(img_b_aligned_, rect(), right_clip);
        draw_in_rect(img_a_, rect(), left_clip);
        if (img_a_.isNull() && img_b_aligned_.isNull()) {
            draw_centered_notice(p, this, rect(), "Load Image A and Image B for Swipe");
        }
        // Crisp divider line and draggable circular grab handle at vertical midpoint.
        p.save();
        p.setRenderHint(QPainter::Antialiasing, true);
        p.setPen(QPen(accent, 2));
        p.drawLine(split_x, 0, split_x, height());
        const int hy = height() / 2;
        constexpr int kHandleRadius = 14;
        p.setBrush(surface);
        p.setPen(QPen(accent, 2));
        p.drawEllipse(QPoint(split_x, hy), kHandleRadius, kHandleRadius);
        QFont hf = p.font();
        hf.setBold(true);
        hf.setPointSize(9);
        p.setFont(hf);
        p.setPen(text_color);
        p.drawText(QRect(split_x - kHandleRadius, hy - kHandleRadius, kHandleRadius * 2, kHandleRadius * 2),
                   Qt::AlignCenter, "<>");
        p.restore();
        if (split_x > 44) draw_pill_badge(p, this, "A", QPoint(10, 10));
        if (width() - split_x > 44) draw_pill_badge(p, this, "B", QPoint(width() - 10, 10), true);
    } else if (mode_ == Mode::Blink) {
        const bool showing_b = blink_show_b_ && !img_b_aligned_.isNull();
        const QImage& active = showing_b ? img_b_aligned_ : (!img_a_.isNull() ? img_a_ : img_b_aligned_);
        const bool actual_b = showing_b || (img_a_.isNull() && !img_b_aligned_.isNull());
        draw_in_rect(active, rect(), rect());
        if (active.isNull()) {
            draw_centered_notice(p, this, rect(), "Load Image A and Image B for Blink");
        }
        QString badge = actual_b ? "Blink: B" : "Blink: A";
        if (blink_paused_) badge += " (paused)";
        draw_pill_badge(p, this, badge, QPoint(10, 10));
    } else if (mode_ == Mode::Diff) {
        if (!diff_img_.isNull()) {
            draw_in_rect(diff_img_, rect(), rect());
            const QString badge = (diff_style_ == DiffStyle::AbsDiff)
                                      ? QString("Abs diff (%1x)").arg(diff_gain_, 0, 'f', 0)
                                      : QString("Diff heatmap (%1x)").arg(diff_gain_, 0, 'f', 0);
            draw_pill_badge(p, this, badge, QPoint(10, 10));
            if (metrics_.has_value() && metrics_->mae == 0.0) {
                draw_centered_notice(p, this, rect(), "Identical pair (0 diff)");
            }
        } else if (!img_a_.isNull()) {
            draw_in_rect(img_a_, rect(), rect(), 0.35);
            draw_centered_notice(p, this, rect(), "Load Image B to compute Difference");
        } else {
            draw_centered_notice(p, this, rect(), "Load Image A and Image B for Difference");
        }
    } else if (mode_ == Mode::Edges) {
        draw_in_rect(edges_img_, rect(), rect());
        if (edges_img_.isNull()) {
            draw_centered_notice(p, this, rect(), "Load Image A or Image B for Edges");
        } else {
            QString badge = "Edges: A cyan / B coral";
            if (edge_style_ == EdgeStyle::Diff) badge = "Edges: |A - B| diff";
            else if (edge_style_ == EdgeStyle::A) badge = "Edges: A";
            else if (edge_style_ == EdgeStyle::B) badge = "Edges: B";
            draw_pill_badge(p, this, badge, QPoint(10, 10));
        }
    } else if (mode_ == Mode::Blend) {
        // Source-over an opaque base once. Fading both layers would lose alpha.
        draw_in_rect(img_a_, rect(), rect());
        draw_in_rect(img_b_aligned_, rect(), rect(), swipe_ratio_);
        draw_pill_badge(p, this, tr("Blend · B %1%").arg(qRound(100 * swipe_ratio_)), QPoint(10, 10));
    } else if (mode_ == Mode::AOnly) {
        draw_in_rect(img_a_, rect(), rect());
        if (img_a_.isNull()) draw_centered_notice(p, this, rect(), "No image (A)");
        draw_pill_badge(p, this, "A", QPoint(10, 10));
    } else if (mode_ == Mode::BOnly) {
        draw_in_rect(img_b_aligned_, rect(), rect());
        if (img_b_aligned_.isNull()) draw_centered_notice(p, this, rect(), "No image (B)");
        draw_pill_badge(p, this, "B", QPoint(10, 10));
    }
    if (hasFocus()) {
        p.setPen(QPen(ui::theme_color(this, QStringLiteral("focus_ring")), 2));
        p.setBrush(Qt::NoBrush);
        p.drawRect(rect().adjusted(1, 1, -1, -1));
    } else {
        p.setPen(QPen(border, 1));
        p.setBrush(Qt::NoBrush);
        p.drawRect(rect().adjusted(0, 0, -1, -1));
    }
}

void InspectCanvasWidget::wheelEvent(QWheelEvent* event) {
    const double factor = wheel_factor(-event->angleDelta().y());
    const QPointF pt = event->position();
    const double local_x = (mode_ == Mode::Side && pt.x() > width() * 0.5) ? (pt.x() - width() * 0.5) : pt.x();
    view_ = zoom_at(view_, factor, local_x, pt.y());
    update();
}

void InspectCanvasWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        const QPointF pt = event->position();
        if (mode_ == Mode::Swipe && hit_test_swipe_divider(pt.x(), width(), swipe_ratio_)) {
            dragging_swipe_ = true;
            setCursor(Qt::SplitHCursor);
            set_swipe_ratio(swipe_ratio_from_x(pt.x(), width()));
            return;
        }
        dragging_ = true;
        moved_during_drag_ = false;
        press_mouse_ = pt;
        last_mouse_ = pt;
    }
}

void InspectCanvasWidget::mouseMoveEvent(QMouseEvent* event) {
    const QPointF pt = event->position();
    if (dragging_swipe_) {
        setCursor(Qt::SplitHCursor);
        set_swipe_ratio(swipe_ratio_from_x(pt.x(), width()));
    } else if (dragging_) {
        const QPointF delta = pt - last_mouse_;
        last_mouse_ = pt;
        if ((pt - press_mouse_).manhattanLength() >= 4.0) {
            moved_during_drag_ = true;
        }
        view_ = pan_by(view_, delta.x(), delta.y());
        update();
    } else if (mode_ == Mode::Swipe) {
        if (hit_test_swipe_divider(pt.x(), width(), swipe_ratio_)) {
            setCursor(Qt::SplitHCursor);
        } else {
            unsetCursor();
        }
    }

    const double local_x = (mode_ == Mode::Side && pt.x() > width() * 0.5) ? (pt.x() - width() * 0.5) : pt.x();
    const auto [ix, iy] = screen_to_image(view_, local_x, pt.y());
    const auto pa = pixel_at(core_a_, ix, iy);
    const auto pb = pixel_at(core_b_fit_, ix, iy);
    const auto cd = channel_diff(pa, pb);
    QString msg = QString("(%1, %2) A: %3 | B: %4")
                      .arg(ix)
                      .arg(iy)
                      .arg(QString::fromStdString(pixel_text(pa)),
                           QString::fromStdString(pixel_text(pb)));
    if (cd.has_value()) {
        msg += QString(" | Δ(%1,%2,%3)").arg(cd->r).arg(cd->g).arg(cd->b);
    }
    emit pixel_probed(msg);
}

void InspectCanvasWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        if (mode_ == Mode::Blink && dragging_ && !moved_during_drag_) {
            toggle_blink();
        }
        dragging_ = false;
        dragging_swipe_ = false;
        if (mode_ == Mode::Swipe && hit_test_swipe_divider(event->position().x(), width(), swipe_ratio_)) {
            setCursor(Qt::SplitHCursor);
        } else {
            unsetCursor();
        }
    }
}

void InspectCanvasWidget::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    fit_to_viewport();
}

}  // namespace rp::dashboard::inspect
