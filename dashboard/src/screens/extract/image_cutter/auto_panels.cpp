#include "auto_panels.hpp"

#include "screens/extract/options/options_model.hpp"

#include <QDir>
#include <QFileInfo>
#include <QPointF>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <limits>

namespace rp::dashboard::extract {

namespace {

constexpr double kPi = 3.14159265358979323846;

struct GrayPage {
    int w{0};
    int h{0};
    bool dark_bg{false};
    int white_thresh{235};
    int black_thresh{20};
    std::vector<uint8_t> bg_mask;  // 1 = gutter/background pixel, 0 = ink/content

    bool is_bg(int x, int y) const {
        if (x < 0 || y < 0 || x >= w || y >= h) return true;
        return bg_mask[static_cast<size_t>(y) * w + x] != 0;
    }
};

std::string to_lower_str(std::string s) {
    for (char& c : s) c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string format_panel_filename(const std::string& stem, int index_1based) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "_p%03d.png", index_1based);
    return (stem.empty() ? std::string("page") : stem) + buf;
}

GrayPage build_gray_page(const QImage& src, const AutoPanelParams& params) {
    GrayPage page;
    QImage argb = src.convertToFormat(QImage::Format_ARGB32);
    page.w = argb.width();
    page.h = argb.height();
    page.white_thresh = std::clamp(params.white_threshold, 128, 255);
    page.black_thresh = std::clamp(params.black_threshold, 0, 127);

    std::vector<uint8_t> luma(static_cast<size_t>(page.w) * page.h);
    int64_t border_sum = 0;
    int64_t border_cnt = 0;
    for (int y = 0; y < page.h; ++y) {
        const QRgb* row = reinterpret_cast<const QRgb*>(argb.constScanLine(y));
        for (int x = 0; x < page.w; ++x) {
            const QRgb px = row[x];
            const int a = qAlpha(px);
            const int r = (qRed(px) * a + 255 * (255 - a)) / 255;
            const int g = (qGreen(px) * a + 255 * (255 - a)) / 255;
            const int b = (qBlue(px) * a + 255 * (255 - a)) / 255;
            const uint8_t lum = static_cast<uint8_t>((299 * r + 587 * g + 114 * b) / 1000);
            luma[static_cast<size_t>(y) * page.w + x] = lum;
            if (x == 0 || y == 0 || x == page.w - 1 || y == page.h - 1) {
                border_sum += lum;
                ++border_cnt;
            }
        }
    }
    page.dark_bg = (border_cnt > 0) && (border_sum / border_cnt < 96);
    page.bg_mask.resize(luma.size());
    for (size_t i = 0; i < luma.size(); ++i) {
        page.bg_mask[i] = page.dark_bg ? (luma[i] <= page.black_thresh ? 1 : 0)
                                       : (luma[i] >= page.white_thresh ? 1 : 0);
    }
    return page;
}

using PolyF = std::vector<QPointF>;

QRectF poly_bounds(const PolyF& poly) {
    if (poly.empty()) return {};
    double min_x = poly[0].x(), max_x = poly[0].x();
    double min_y = poly[0].y(), max_y = poly[0].y();
    for (const auto& pt : poly) {
        min_x = std::min(min_x, pt.x());
        max_x = std::max(max_x, pt.x());
        min_y = std::min(min_y, pt.y());
        max_y = std::max(max_y, pt.y());
    }
    return QRectF(QPointF(min_x, min_y), QPointF(max_x, max_y));
}

double poly_area(const PolyF& poly) {
    if (poly.size() < 3) return 0.0;
    double sum = 0.0;
    for (size_t i = 0; i < poly.size(); ++i) {
        const auto& a = poly[i];
        const auto& b = poly[(i + 1) % poly.size()];
        sum += a.x() * b.y() - b.x() * a.y();
    }
    return std::abs(sum) * 0.5;
}

// Sutherland-Hodgman clip against half-plane: dot(p - origin, normal) >= 0.
PolyF clip_half_plane(const PolyF& poly, const QPointF& origin, const QPointF& normal) {
    PolyF out;
    if (poly.empty()) return out;
    auto dist = [&](const QPointF& p) {
        return (p.x() - origin.x()) * normal.x() + (p.y() - origin.y()) * normal.y();
    };
    QPointF prev = poly.back();
    double prev_d = dist(prev);
    for (const auto& curr : poly) {
        const double curr_d = dist(curr);
        const bool curr_in = curr_d >= -1e-6;
        const bool prev_in = prev_d >= -1e-6;
        if (curr_in) {
            if (!prev_in && std::abs(prev_d - curr_d) > 1e-9) {
                const double t = prev_d / (prev_d - curr_d);
                out.push_back(QPointF(prev.x() + t * (curr.x() - prev.x()),
                                      prev.y() + t * (curr.y() - prev.y())));
            }
            out.push_back(curr);
        } else if (prev_in && std::abs(prev_d - curr_d) > 1e-9) {
            const double t = prev_d / (prev_d - curr_d);
            out.push_back(QPointF(prev.x() + t * (curr.x() - prev.x()),
                                  prev.y() + t * (curr.y() - prev.y())));
        }
        prev = curr;
        prev_d = curr_d;
    }
    return out;
}

bool point_in_poly(const PolyF& poly, double x, double y) {
    bool inside = false;
    for (size_t i = 0, j = poly.size() - 1; i < poly.size(); j = i++) {
        const double xi = poly[i].x(), yi = poly[i].y();
        const double xj = poly[j].x(), yj = poly[j].y();
        if (((yi > y) != (yj > y)) &&
            (x < (xj - xi) * (y - yi) / (yj - yi + 1e-12) + xi)) {
            inside = !inside;
        }
    }
    return inside;
}

double line_bg_ratio(const GrayPage& page, const PolyF& poly,
                     const QPointF& origin, const QPointF& normal, int& out_samples) {
    // Tangent along the cut line (perpendicular to normal)
    const QPointF tangent(-normal.y(), normal.x());
    const QRectF bb = poly_bounds(poly);
    const double span = std::hypot(bb.width(), bb.height());
    double min_t = span, max_t = -span;
    for (const auto& pt : poly) {
        const double t = (pt.x() - origin.x()) * tangent.x() + (pt.y() - origin.y()) * tangent.y();
        min_t = std::min(min_t, t);
        max_t = std::max(max_t, t);
    }
    // Sample every 1 px along tangent inside polygon.
    int total = 0;
    int bg = 0;
    const int steps = std::max(1, static_cast<int>(std::ceil(max_t - min_t)));
    for (int i = 0; i <= steps; ++i) {
        const double t = min_t + (max_t - min_t) * (static_cast<double>(i) / steps);
        const double fx = origin.x() + tangent.x() * t;
        const double fy = origin.y() + tangent.y() * t;
        if (!point_in_poly(poly, fx, fy)) continue;
        ++total;
        if (page.is_bg(static_cast<int>(std::lround(fx)), static_cast<int>(std::lround(fy)))) {
            ++bg;
        }
    }
    out_samples = total;
    return total > 0 ? static_cast<double>(bg) / total : 0.0;
}

struct CutCandidate {
    bool valid{false};
    double score{0.0};
    QPointF origin;
    QPointF normal;
    double half_gap{0.0};
    PolyF side_a;
    PolyF side_b;
};

bool valid_child(const PolyF& child, int min_px) {
    if (child.size() < 3) return false;
    const QRectF bb = poly_bounds(child);
    return bb.width() >= min_px && bb.height() >= min_px &&
           poly_area(child) >= static_cast<double>(min_px) * min_px * 0.6;
}

CutCandidate find_best_cut_for_angle(const GrayPage& page,
                                     const PolyF& poly,
                                     double normal_deg,
                                     const AutoPanelParams& params,
                                     bool prefer_axis_aligned) {
    CutCandidate best;
    const double rad = normal_deg * kPi / 180.0;
    const QPointF normal(std::cos(rad), std::sin(rad));
    const QRectF bb = poly_bounds(poly);
    const QPointF center = bb.center();

    double min_d = std::numeric_limits<double>::max();
    double max_d = -std::numeric_limits<double>::max();
    for (const auto& pt : poly) {
        const double d = (pt.x() - center.x()) * normal.x() + (pt.y() - center.y()) * normal.y();
        min_d = std::min(min_d, d);
        max_d = std::max(max_d, d);
    }
    const int d_lo = static_cast<int>(std::ceil(min_d)) + params.min_panel_px / 2;
    const int d_hi = static_cast<int>(std::floor(max_d)) - params.min_panel_px / 2;
    if (d_hi <= d_lo) return best;

    // Scan projection offsets and track contiguous gutter runs.
    bool in_run = false;
    int run_start = 0;
    int run_len = 0;
    double run_ratio_sum = 0.0;
    auto flush_run = [&](int end_d) {
        if (run_len < params.min_gutter_px) {
            in_run = false;
            run_len = 0;
            run_ratio_sum = 0.0;
            return;
        }
        const double mid_d = 0.5 * (run_start + end_d - 1);
        const double half_gap = std::max(0.0, run_len * 0.5 - 0.5);
        const QPointF origin(center.x() + normal.x() * mid_d, center.y() + normal.y() * mid_d);
        const QPointF off_a(origin.x() - normal.x() * half_gap, origin.y() - normal.y() * half_gap);
        const QPointF off_b(origin.x() + normal.x() * half_gap, origin.y() + normal.y() * half_gap);
        PolyF side_a = clip_half_plane(poly, off_a, QPointF(-normal.x(), -normal.y()));
        PolyF side_b = clip_half_plane(poly, off_b, normal);
        if (valid_child(side_a, params.min_panel_px) && valid_child(side_b, params.min_panel_px)) {
            const double avg_ratio = run_ratio_sum / run_len;
            const double area_balance =
                std::min(poly_area(side_a), poly_area(side_b)) /
                std::max(1.0, std::max(poly_area(side_a), poly_area(side_b)));
            const double score = run_len * avg_ratio * (0.6 + 0.4 * area_balance) *
                                 (prefer_axis_aligned ? 1.15 : 1.0);
            if (!best.valid || score > best.score) {
                best.valid = true;
                best.score = score;
                best.origin = origin;
                best.normal = normal;
                best.half_gap = half_gap;
                best.side_a = std::move(side_a);
                best.side_b = std::move(side_b);
            }
        }
        in_run = false;
        run_len = 0;
        run_ratio_sum = 0.0;
    };

    for (int d = d_lo; d <= d_hi; ++d) {
        const QPointF origin(center.x() + normal.x() * d, center.y() + normal.y() * d);
        int samples = 0;
        const double ratio = line_bg_ratio(page, poly, origin, normal, samples);
        if (samples >= params.min_panel_px / 2 && ratio >= params.gutter_ratio) {
            if (!in_run) {
                in_run = true;
                run_start = d;
                run_len = 1;
                run_ratio_sum = ratio;
            } else {
                ++run_len;
                run_ratio_sum += ratio;
            }
        } else if (in_run) {
            flush_run(d);
        }
    }
    if (in_run) flush_run(d_hi + 1);
    return best;
}

PolyF trim_border_rect(const GrayPage& page, const AutoPanelParams& params) {
    int left = 0, right = page.w - 1, top = 0, bottom = page.h - 1;
    auto row_bg = [&](int y) {
        int bg = 0;
        for (int x = left; x <= right; ++x) bg += page.is_bg(x, y) ? 1 : 0;
        return static_cast<double>(bg) / std::max(1, right - left + 1);
    };
    auto col_bg = [&](int x) {
        int bg = 0;
        for (int y = top; y <= bottom; ++y) bg += page.is_bg(x, y) ? 1 : 0;
        return static_cast<double>(bg) / std::max(1, bottom - top + 1);
    };
    while (top < bottom && row_bg(top) >= params.gutter_ratio) ++top;
    while (bottom > top && row_bg(bottom) >= params.gutter_ratio) --bottom;
    while (left < right && col_bg(left) >= params.gutter_ratio) ++left;
    while (right > left && col_bg(right) >= params.gutter_ratio) --right;
    if (right - left + 1 < params.min_panel_px || bottom - top + 1 < params.min_panel_px) {
        return {QPointF(0, 0), QPointF(page.w, 0), QPointF(page.w, page.h), QPointF(0, page.h)};
    }
    return {QPointF(left, top), QPointF(right + 1, top),
            QPointF(right + 1, bottom + 1), QPointF(left, bottom + 1)};
}

void split_recursive(const GrayPage& page,
                     const PolyF& poly,
                     const AutoPanelParams& params,
                     int depth,
                     const std::function<bool()>& stop,
                     std::vector<PolyF>& out_leaves) {
    if (stop && stop()) return;
    if (depth >= 12 || out_leaves.size() >= 64) {
        out_leaves.push_back(poly);
        return;
    }
    // 1. Try axis-aligned horizontal (normal=90°) and vertical (normal=0°) gutter projections first.
    CutCandidate best = find_best_cut_for_angle(page, poly, 90.0, params, true);
    CutCandidate vert = find_best_cut_for_angle(page, poly, 0.0, params, true);
    if (vert.valid && (!best.valid || vert.score > best.score)) best = std::move(vert);

    // 2. If no axis-aligned cut exists, scan deterministic slanted angles around 0° and 90°.
    if (!best.valid && params.max_slant_deg > 0.0 && params.slant_step_deg > 0.0) {
        for (double delta = params.slant_step_deg; delta <= params.max_slant_deg + 1e-6;
             delta += params.slant_step_deg) {
            if (stop && stop()) return;
            for (double base : {0.0, 90.0}) {
                for (double sgn : {-1.0, 1.0}) {
                    CutCandidate cand =
                        find_best_cut_for_angle(page, poly, base + sgn * delta, params, false);
                    if (cand.valid && (!best.valid || cand.score > best.score)) {
                        best = std::move(cand);
                    }
                }
            }
        }
    }

    if (!best.valid) {
        out_leaves.push_back(poly);
        return;
    }
    split_recursive(page, best.side_a, params, depth + 1, stop, out_leaves);
    split_recursive(page, best.side_b, params, depth + 1, stop, out_leaves);
}

QPolygon to_qpolygon(const PolyF& poly, int max_w, int max_h) {
    QPolygon out;
    out.reserve(static_cast<int>(poly.size()));
    for (const auto& pt : poly) {
        const int x = std::clamp(static_cast<int>(std::lround(pt.x())), 0, std::max(0, max_w - 1));
        const int y = std::clamp(static_cast<int>(std::lround(pt.y())), 0, std::max(0, max_h - 1));
        if (out.isEmpty() || out.last() != QPoint(x, y)) out.append(QPoint(x, y));
    }
    if (out.size() > 1 && out.first() == out.last()) out.removeLast();
    return out;
}

}  // namespace

std::string to_string(ReadingOrder order) {
    return order == ReadingOrder::Rtl ? "rtl" : "ltr";
}

ReadingOrder parse_reading_order(const std::string& raw) {
    return to_lower_str(raw) == "rtl" ? ReadingOrder::Rtl : ReadingOrder::Ltr;
}

void sort_panels_reading_order(std::vector<DetectedPanel>& panels,
                               ReadingOrder order,
                               const std::string& stem) {
    if (panels.empty()) return;
    struct RowItem {
        DetectedPanel panel;
        QRect bbox;
        double cy;
        double cx;
    };
    std::vector<RowItem> items;
    items.reserve(panels.size());
    for (auto& p : panels) {
        const QRect b = p.polygon.boundingRect();
        items.push_back({std::move(p), b, static_cast<double>(b.center().y()),
                     static_cast<double>(b.center().x())});
    }
    std::sort(items.begin(), items.end(), [](const RowItem& a, const RowItem& b) {
        return a.cy < b.cy;
    });
    std::vector<std::vector<RowItem>> rows;
    for (auto& it : items) {
        if (rows.empty()) {
            rows.push_back({std::move(it)});
            continue;
        }
        auto& cur_row = rows.back();
        const double row_cy = cur_row.front().cy;
        const int min_h = std::max(1, std::min(cur_row.front().bbox.height(), it.bbox.height()));
        if (std::abs(it.cy - row_cy) <= min_h * 0.4) {
            cur_row.push_back(std::move(it));
        } else {
            rows.push_back({std::move(it)});
        }
    }
    panels.clear();
    int idx = 1;
    for (auto& row : rows) {
        std::sort(row.begin(), row.end(), [order](const RowItem& a, const RowItem& b) {
            return order == ReadingOrder::Rtl ? (a.cx > b.cx) : (a.cx < b.cx);
        });
        for (auto& it : row) {
            it.panel.index = idx;
            it.panel.filename = format_panel_filename(stem, idx);
            ++idx;
            panels.push_back(std::move(it.panel));
        }
    }
}

std::vector<DetectedPanel> detect_comic_panels(const QImage& image,
                                               const std::string& stem,
                                               const AutoPanelParams& params,
                                               const std::function<bool()>& stop) {
    std::vector<DetectedPanel> result;
    if (image.isNull() || image.width() < params.min_panel_px ||
        image.height() < params.min_panel_px) {
        return result;
    }
    const GrayPage page = build_gray_page(image, params);
    const PolyF outer = trim_border_rect(page, params);
    std::vector<PolyF> leaves;
    split_recursive(page, outer, params, 0, stop, leaves);
    if (stop && stop()) return result;
    result.reserve(leaves.size());
    for (const auto& leaf : leaves) {
        QPolygon poly = to_qpolygon(leaf, image.width(), image.height());
        if (poly.size() >= 3) {
            DetectedPanel p;
            p.polygon = std::move(poly);
            result.push_back(std::move(p));
        }
    }
    sort_panels_reading_order(result, params.order, stem);
    return result;
}

}  // namespace rp::dashboard::extract
