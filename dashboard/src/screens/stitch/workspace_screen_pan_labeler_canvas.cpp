#include "pan_labeler_detail.hpp"

#include "ui/theme/theme_colors.hpp"

#include <QImageReader>
#include <QMetaObject>
#include <QMouseEvent>
#include <QPainter>
#include <QScrollBar>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>

namespace rp::dashboard::stitch {
namespace {

constexpr int kCellW = 82;
constexpr int kCellH = 104;
constexpr int kThumbCache = 384;
constexpr int kPreviewCache = 32;
constexpr int kThumbW = 70;
constexpr int kThumbH = 68;

}  // namespace

QImage pan_labeler_decode_scaled(const QString& path, const QSize& bound) {
    QImageReader reader(path);
    reader.setAutoTransform(true);
    const QSize stored = reader.size();
    if (stored.isValid() && bound.isValid() &&
        (stored.width() > bound.width() || stored.height() > bound.height())) {
        reader.setScaledSize(stored.scaled(bound, Qt::KeepAspectRatio).expandedTo(QSize(1, 1)));
    }
    return reader.read();
}

QImage pan_labeler_blend_onion_skin(const QImage& curr, const QImage& next) {
    if (curr.isNull()) return next;
    if (next.isNull()) return curr;
    QImage a = curr.convertToFormat(QImage::Format_RGB32);
    QImage b = (next.size() == a.size() ? next : next.scaled(a.size(), Qt::IgnoreAspectRatio,
                                                              Qt::FastTransformation))
                   .convertToFormat(QImage::Format_RGB32);
    QImage out(a.size(), QImage::Format_RGB32);
    for (int y = 0; y < a.height(); ++y) {
        const auto* ra = reinterpret_cast<const QRgb*>(a.constScanLine(y));
        const auto* rb = reinterpret_cast<const QRgb*>(b.constScanLine(y));
        auto* ro = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < a.width(); ++x) {
            ro[x] = qRgb((qRed(ra[x]) + qRed(rb[x])) / 2,
                         (qGreen(ra[x]) + qGreen(rb[x])) / 2,
                         (qBlue(ra[x]) + qBlue(rb[x])) / 2);
        }
    }
    return out;
}

QImage pan_labeler_blend_motion_diff(const QImage& curr, const QImage& next) {
    if (curr.isNull()) return next;
    if (next.isNull()) return curr;
    QImage a = curr.convertToFormat(QImage::Format_RGB32);
    QImage b = (next.size() == a.size() ? next : next.scaled(a.size(), Qt::IgnoreAspectRatio,
                                                              Qt::FastTransformation))
                   .convertToFormat(QImage::Format_RGB32);
    QImage out(a.size(), QImage::Format_RGB32);
    for (int y = 0; y < a.height(); ++y) {
        const auto* ra = reinterpret_cast<const QRgb*>(a.constScanLine(y));
        const auto* rb = reinterpret_cast<const QRgb*>(b.constScanLine(y));
        auto* ro = reinterpret_cast<QRgb*>(out.scanLine(y));
        for (int x = 0; x < a.width(); ++x) {
            const int dr = std::min(255, std::abs(qRed(ra[x]) - qRed(rb[x])) * 3);
            const int dg = std::min(255, std::abs(qGreen(ra[x]) - qGreen(rb[x])) * 3);
            const int db = std::min(255, std::abs(qBlue(ra[x]) - qBlue(rb[x])) * 3);
            ro[x] = qRgb(dr, dg, db);
        }
    }
    return out;
}

// ============================================================================
// PanLabelerFilmstrip
// ============================================================================

PanLabelerFilmstrip::PanLabelerFilmstrip(PanLabelerWidget* owner)
    : QAbstractScrollArea(owner), owner_(owner), thumbs_(kThumbCache) {
    setMinimumHeight(124);
    setFocusPolicy(Qt::StrongFocus);
    setHorizontalScrollBarPolicy(Qt::ScrollBarAsNeeded);
    setVerticalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    viewport()->setAutoFillBackground(false);
    setToolTip(
        "Click a frame to jump · Right-click or Shift+click a frame to toggle a cut after it · "
        "Mouse wheel scrolls horizontally.");
    pool_.setMaxThreadCount(2);
}

PanLabelerFilmstrip::~PanLabelerFilmstrip() {
    generation_.fetch_add(1);
    pool_.clear();
    pool_.waitForDone();
}

void PanLabelerFilmstrip::reload() {
    generation_.fetch_add(1);
    pending_.clear();
    failed_.clear();
    thumbs_.clear();
    painted_.clear();
    decode_requests_ = 0;
    sync_page_to_current();
    update_scroll_range();
    horizontalScrollBar()->setValue(0);
    viewport()->update();
    request_visible();
}

void PanLabelerFilmstrip::refresh_marks() { viewport()->update(); }

void PanLabelerFilmstrip::set_paged(bool paged, int page_size) {
    paged_ = paged;
    page_size_ = std::clamp(page_size, 1, 10000);
    sync_page_to_current();
    update_scroll_range();
    horizontalScrollBar()->setValue(0);
    viewport()->update();
    request_visible();
}

int PanLabelerFilmstrip::page_end() const {
    const int n = owner_ ? static_cast<int>(owner_->session().frames.size()) : 0;
    if (!paged_) return n;
    return std::min(n, page_start_ + page_size_);
}

void PanLabelerFilmstrip::step_page(int direction) {
    if (!paged_ || !owner_) return;
    const int n = static_cast<int>(owner_->session().frames.size());
    if (n <= 0) return;
    const int next = std::clamp(page_start_ + direction * page_size_, 0,
                                std::max(0, ((n - 1) / page_size_) * page_size_));
    if (next == page_start_) return;
    page_start_ = next;
    update_scroll_range();
    horizontalScrollBar()->setValue(0);
    owner_->jump_to(page_start_);
}

void PanLabelerFilmstrip::ensure_visible(int idx) {
    if (paged_) {
        const int start = (std::max(0, idx) / page_size_) * page_size_;
        if (start != page_start_) {
            page_start_ = start;
            update_scroll_range();
            horizontalScrollBar()->setValue(0);
        }
    }
    const int local = idx - page_start();
    const int x = 8 + local * kCellW;
    const int view_w = viewport()->width();
    const int left = horizontalScrollBar()->value();
    if (x < left) horizontalScrollBar()->setValue(std::max(0, x - 8));
    else if (x + kCellW > left + view_w)
        horizontalScrollBar()->setValue(x + kCellW - view_w + 8);
}

std::pair<int, int> PanLabelerFilmstrip::visible_frame_range() const {
    if (!owner_ || owner_->session().frames.empty()) return {0, 0};
    const int origin = page_start();
    const int limit = page_end();
    const int scroll = horizontalScrollBar()->value();
    const int view_w = viewport()->width();
    const int first = std::clamp(origin + std::max(0, (scroll - 8) / kCellW), origin,
                                 std::max(origin, limit - 1));
    const int last = std::clamp(origin + (scroll + view_w - 8) / kCellW, first,
                                std::max(first, limit - 1));
    return {first, last};
}

void PanLabelerFilmstrip::resizeEvent(QResizeEvent* event) {
    QAbstractScrollArea::resizeEvent(event);
    update_scroll_range();
    request_visible();
}

void PanLabelerFilmstrip::scrollContentsBy(int, int) {
    generation_.fetch_add(1);
    pending_.clear();
    viewport()->update();
    request_visible();
}

void PanLabelerFilmstrip::paintEvent(QPaintEvent*) {
    QPainter p(viewport());
    const QColor ground = ui::theme_color(this, QStringLiteral("bg"));
    const QColor surface = ui::theme_color(this, QStringLiteral("surface"));
    const QColor border = ui::theme_color(this, QStringLiteral("border_strong"));
    const QColor text = ui::theme_color(this, QStringLiteral("text"));
    const QColor muted = ui::theme_color(this, QStringLiteral("muted"));
    const QColor col_v = ui::theme_color(this, QStringLiteral("info"));
    const QColor col_h = ui::theme_color(this, QStringLiteral("ok"));
    const QColor col_sug = ui::theme_color(this, QStringLiteral("warn"));
    const QColor col_cut = ui::theme_color(this, QStringLiteral("error"));

    p.fillRect(viewport()->rect(), ground.isValid() ? ground : QColor(18, 18, 22));
    painted_.clear();
    if (!owner_) return;
    const auto& s = owner_->session();
    const int n = static_cast<int>(s.frames.size());
    if (n <= 0) {
        p.setPen(muted.isValid() ? muted : QColor(150, 150, 165));
        p.drawText(viewport()->rect(), Qt::AlignCenter,
                   "Load a frames directory above to browse the virtualized filmstrip.");
        return;
    }

    const int origin = page_start();
    const int limit = page_end();
    const int scroll = horizontalScrollBar()->value();
    const int view_w = viewport()->width();
    int first = origin + std::max(0, (scroll - 8) / kCellW);
    int last = origin + (scroll + view_w - 8) / kCellW + 1;
    first = std::max(origin, first);
    last = std::min(limit - 1, last);

    int draft_lo = -1;
    int draft_hi = -1;
    bool draft_crosses = false;
    if (s.pan_start && s.pan_end) {
        draft_lo = std::min(*s.pan_start, *s.pan_end);
        draft_hi = std::max(*s.pan_start, *s.pan_end);
        draft_crosses = pan_labeler_span_crosses_cut(s, draft_lo, draft_hi);
    }

    QFont f = p.font();
    f.setPixelSize(10);
    p.setFont(f);

    for (int i = first; i <= last; ++i) {
        painted_.push_back(i);
        const int local = i - origin;
        const QRect cell(8 + local * kCellW - scroll, 8, 72, kCellH);

        p.fillRect(cell, surface.isValid() ? surface : QColor(28, 28, 36));
        if (draft_lo >= 0 && i >= draft_lo && i <= draft_hi) {
            QColor wash = draft_crosses ? col_cut : col_sug;
            wash.setAlpha(48);
            p.fillRect(cell, wash);
        }

        const QRect thumb_rect(cell.left() + 2, cell.top() + 6, cell.width() - 4, kThumbH);
        if (const QPixmap* hit = thumbs_.object(i)) {
            const QPixmap scaled =
                hit->scaled(thumb_rect.size(), Qt::KeepAspectRatio, Qt::FastTransformation);
            const int x = thumb_rect.left() + (thumb_rect.width() - scaled.width()) / 2;
            const int y = thumb_rect.top() + (thumb_rect.height() - scaled.height()) / 2;
            p.drawPixmap(x, y, scaled);
        } else {
            p.fillRect(thumb_rect, QColor(36, 36, 44));
            request_thumb(i);
        }

        for (const auto& sug : s.suggestions) {
            if (i >= sug.start_idx && i <= sug.end_idx) {
                p.fillRect(QRect(cell.left() + 1, cell.top() + 1, cell.width() - 2, 4), col_sug);
                break;
            }
        }
        for (const auto& pan : s.pans) {
            if (i >= pan.start_idx && i <= pan.end_idx) {
                p.fillRect(QRect(cell.left() + 1, cell.bottom() - 5, cell.width() - 2, 5),
                           pan.axis == "vertical" ? col_v : col_h);
                break;
            }
        }

        if (s.pan_start && *s.pan_start == i) {
            p.fillRect(QRect(cell.left() + 2, cell.top() + 7, 14, 14), col_sug);
            p.setPen(QColor(15, 15, 20));
            p.drawText(QRect(cell.left() + 2, cell.top() + 7, 14, 14), Qt::AlignCenter, "[");
        }
        if (s.pan_end && *s.pan_end == i) {
            p.fillRect(QRect(cell.right() - 16, cell.top() + 7, 14, 14), col_sug);
            p.setPen(QColor(15, 15, 20));
            p.drawText(QRect(cell.right() - 16, cell.top() + 7, 14, 14), Qt::AlignCenter, "]");
        }

        const bool is_curr = (i == s.current_idx);
        const bool is_next = (owner_->side_by_side() && i == s.current_idx + 1);
        if (is_curr) {
            p.setPen(QPen(col_sug, 2));
        } else if (is_next) {
            p.setPen(QPen(col_v, 1.5, Qt::DashLine));
        } else {
            p.setPen(QPen(border.isValid() ? border : QColor(85, 85, 100), 1));
        }
        p.drawRect(cell);

        p.setPen(is_curr ? col_sug : (text.isValid() ? text : QColor(220, 220, 230)));
        p.drawText(cell.adjusted(2, 75, -2, -16), Qt::AlignCenter, QString("#%1").arg(i));
        p.setPen(muted.isValid() ? muted : QColor(160, 160, 175));
        p.drawText(cell.adjusted(2, 88, -2, -6), Qt::AlignCenter,
                   QString::fromStdString(s.frames[static_cast<size_t>(i)].filename).right(10));

        const bool cut = std::any_of(s.cuts.begin(), s.cuts.end(),
                                     [&](const PanCutMark& c) { return c.after_idx == i; });
        if (cut) {
            const int cx = cell.right() + 5;
            p.setPen(QPen(col_cut, 3));
            p.drawLine(cx, 4, cx, viewport()->height() - 4);
            p.fillRect(QRect(cx - 4, 3, 9, 8), col_cut);
            p.fillRect(QRect(cx - 4, viewport()->height() - 11, 9, 8), col_cut);
        }
    }
}

void PanLabelerFilmstrip::mousePressEvent(QMouseEvent* event) {
    if (!owner_) return;
    const int local =
        (static_cast<int>(event->position().x()) + horizontalScrollBar()->value() - 8) / kCellW;
    const int idx = page_start() + local;
    if (event->button() == Qt::RightButton ||
        (event->button() == Qt::LeftButton && (event->modifiers() & Qt::ShiftModifier))) {
        owner_->toggle_cut_at(idx);
        return;
    }
    owner_->jump_to(idx);
}

void PanLabelerFilmstrip::wheelEvent(QWheelEvent* event) {
    const int dy = event->angleDelta().y();
    const int dx = event->angleDelta().x();
    const int delta = (dx != 0) ? dx : dy;
    if (delta != 0) {
        const int step = (event->modifiers() & Qt::ShiftModifier) ? kCellW * 6 : kCellW * 2;
        horizontalScrollBar()->setValue(horizontalScrollBar()->value() - (delta > 0 ? step : -step));
        event->accept();
        return;
    }
    QAbstractScrollArea::wheelEvent(event);
}

void PanLabelerFilmstrip::sync_page_to_current() {
    if (!paged_ || !owner_ || owner_->session().frames.empty()) {
        page_start_ = 0;
        return;
    }
    const int idx = owner_->session().current_idx;
    page_start_ = (std::max(0, idx) / page_size_) * page_size_;
}

void PanLabelerFilmstrip::update_scroll_range() {
    const int origin = page_start();
    const int count = std::max(0, page_end() - origin);
    const int content = std::max(0, count * kCellW + 16);
    const int view = std::max(1, viewport()->width());
    horizontalScrollBar()->setRange(0, std::max(0, content - view));
    horizontalScrollBar()->setPageStep(view);
    horizontalScrollBar()->setSingleStep(kCellW);
}

void PanLabelerFilmstrip::request_visible() {
    if (!owner_) return;
    const int origin = page_start();
    const int limit = page_end();
    if (limit <= origin) return;
    const int scroll = horizontalScrollBar()->value();
    const int view_w = viewport()->width();
    int first = origin + std::max(0, (scroll - 8) / kCellW - 2);
    int last = origin + (scroll + view_w - 8) / kCellW + 3;
    first = std::max(origin, first);
    last = std::min(limit - 1, last);
    for (int i = first; i <= last; ++i) request_thumb(i);
}

void PanLabelerFilmstrip::request_thumb(int idx) {
    if (!owner_ || thumbs_.object(idx) || pending_.contains(idx) || failed_.contains(idx)) return;
    const auto& frames = owner_->session().frames;
    if (idx < 0 || idx >= static_cast<int>(frames.size())) return;
    pending_.insert(idx);
    ++decode_requests_;
    const QString path = QString::fromStdString(frames[static_cast<size_t>(idx)].path);
    const int gen = generation_.load();
    pool_.start([this, idx, path, gen] {
        const QImage image = pan_labeler_decode_scaled(path, QSize(kThumbW, kThumbH));
        QMetaObject::invokeMethod(
            this,
            [this, idx, image, gen] {
                if (gen != generation_.load()) return;
                pending_.remove(idx);
                if (!image.isNull()) thumbs_.insert(idx, new QPixmap(QPixmap::fromImage(image)));
                else failed_.insert(idx);
                viewport()->update();
            },
            Qt::QueuedConnection);
    });
}

// ============================================================================
// PanLabelerOverviewBar
// ============================================================================

PanLabelerOverviewBar::PanLabelerOverviewBar(PanLabelerWidget* owner,
                                             PanLabelerFilmstrip* filmstrip)
    : QWidget(owner), owner_(owner), filmstrip_(filmstrip) {
    setFixedHeight(22);
    setCursor(Qt::PointingHandCursor);
    setToolTip(
        "Overview map of the entire loaded slice: amber = suggestions, cyan = vertical pans, "
        "green = horizontal pans, red ticks = cuts. Click or drag to jump.");
}

void PanLabelerOverviewBar::paintEvent(QPaintEvent*) {
    QPainter p(this);
    const QColor ground = ui::theme_color(this, QStringLiteral("surface_alt"));
    const QColor border = ui::theme_color(this, QStringLiteral("border_strong"));
    const QColor col_v = ui::theme_color(this, QStringLiteral("info"));
    const QColor col_h = ui::theme_color(this, QStringLiteral("ok"));
    const QColor col_sug = ui::theme_color(this, QStringLiteral("warn"));
    const QColor col_cut = ui::theme_color(this, QStringLiteral("error"));
    const QColor text = ui::theme_color(this, QStringLiteral("text"));

    const QRect r = rect().adjusted(0, 1, -1, -1);
    p.fillRect(r, ground.isValid() ? ground : QColor(24, 24, 32));
    p.setPen(border.isValid() ? border : QColor(70, 70, 90));
    p.drawRect(r);

    if (!owner_ || owner_->session().frames.empty()) return;
    const auto& s = owner_->session();
    const int n = static_cast<int>(s.frames.size());
    const double inner_w = std::max(1.0, static_cast<double>(r.width() - 4));
    auto x_of = [&](int idx) -> int {
        if (n <= 1) return r.left() + 2;
        return r.left() + 2 + static_cast<int>(std::round(inner_w * idx / static_cast<double>(n - 1)));
    };

    if (filmstrip_) {
        const auto [vf, vl] = filmstrip_->visible_frame_range();
        const int x0 = x_of(vf);
        const int x1 = std::max(x0 + 4, x_of(vl));
        QColor win = text.isValid() ? text : QColor(240, 240, 250);
        win.setAlpha(28);
        p.fillRect(QRect(x0, r.top() + 1, x1 - x0, r.height() - 2), win);
    }

    for (const auto& sug : s.suggestions) {
        const int x0 = x_of(sug.start_idx);
        const int x1 = std::max(x0 + 3, x_of(sug.end_idx));
        p.fillRect(QRect(x0, r.top() + 2, x1 - x0, 6), col_sug);
    }
    for (const auto& pan : s.pans) {
        const int x0 = x_of(pan.start_idx);
        const int x1 = std::max(x0 + 3, x_of(pan.end_idx));
        p.fillRect(QRect(x0, r.bottom() - 8, x1 - x0, 6), pan.axis == "vertical" ? col_v : col_h);
    }
    if (s.pan_start && s.pan_end) {
        const int x0 = x_of(std::min(*s.pan_start, *s.pan_end));
        const int x1 = std::max(x0 + 3, x_of(std::max(*s.pan_start, *s.pan_end)));
        QColor draft = pan_labeler_span_crosses_cut(s, *s.pan_start, *s.pan_end) ? col_cut : col_sug;
        draft.setAlpha(120);
        p.fillRect(QRect(x0, r.top() + 8, x1 - x0, r.height() - 16), draft);
    }
    p.setPen(QPen(col_cut, 2));
    for (const auto& cut : s.cuts) {
        const int cx = x_of(cut.after_idx);
        p.drawLine(cx, r.top() + 1, cx, r.bottom() - 1);
    }

    const int px = x_of(s.current_idx);
    p.setPen(QPen(text.isValid() ? text : QColor(255, 255, 255), 2));
    p.drawLine(px, r.top(), px, r.bottom());
}

void PanLabelerOverviewBar::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton) {
        dragging_ = true;
        scrub_to_x(event->position().x());
    }
}

void PanLabelerOverviewBar::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) scrub_to_x(event->position().x());
}

void PanLabelerOverviewBar::mouseReleaseEvent(QMouseEvent*) { dragging_ = false; }

void PanLabelerOverviewBar::scrub_to_x(double x) {
    if (!owner_ || owner_->session().frames.empty()) return;
    const int n = static_cast<int>(owner_->session().frames.size());
    const double frac = std::clamp((x - 2.0) / std::max(1.0, width() - 4.0), 0.0, 1.0);
    owner_->jump_to(static_cast<int>(std::round(frac * std::max(0, n - 1))));
}

// ============================================================================
// PanLabelerPreviewBank
// ============================================================================

PanLabelerPreviewBank::PanLabelerPreviewBank(PanLabelerWidget* owner)
    : QObject(owner), owner_(owner), cache_(kPreviewCache) {
    pool_.setMaxThreadCount(2);
}

PanLabelerPreviewBank::~PanLabelerPreviewBank() {
    generation_.fetch_add(1);
    pool_.clear();
    pool_.waitForDone();
}

void PanLabelerPreviewBank::reset() {
    generation_.fetch_add(1);
    pending_.clear();
    cache_.clear();
}

const QImage* PanLabelerPreviewBank::cached(const QString& key) { return cache_.object(key); }

void PanLabelerPreviewBank::request(int idx, const QString& path, const QSize& bound) {
    const QString key = key_for(path, bound);
    if (cache_.object(key) || pending_.contains(key)) return;
    pending_.insert(key);
    const int gen = generation_.load();
    pool_.start([this, idx, path, bound, key, gen] {
        const QImage image = pan_labeler_decode_scaled(path, bound);
        QMetaObject::invokeMethod(
            this,
            [this, idx, image, key, gen] {
                if (gen != generation_.load()) return;
                pending_.remove(key);
                if (!image.isNull()) cache_.insert(key, new QImage(image));
                if (owner_ && !image.isNull()) owner_->jump_to(owner_->session().current_idx);
            },
            Qt::QueuedConnection);
    });
}

QString PanLabelerPreviewBank::key_for(const QString& path, const QSize& bound) {
    return QString("%1x%2|%3").arg(bound.width()).arg(bound.height()).arg(path);
}

}  // namespace rp::dashboard::stitch
