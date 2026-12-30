#pragma once

#include "repair_pixels.hpp"

#include <QFile>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QString>
#include <QWidget>

#include <cmath>
#include <string>
#include <vector>

namespace rp::dashboard::stitch::repair {

inline QJsonObject poses(const std::string& path) {
    QFile file(QString::fromStdString(path));
    if (path.empty() || !file.open(QFile::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
}

inline QPoint origin_of(const QJsonObject& doc) {
    const auto p = doc["panorama_origin"].toArray();
    if (p.size() != 2) return QPoint(0, 0);
    return QPoint(qRound(p[0].toDouble()), qRound(p[1].toDouble()));
}

inline bool has_origin(const QJsonObject& doc) {
    return doc["panorama_origin"].toArray().size() == 2;
}

struct EdgeStats {
    int valid = 0;
    int added = 0;
    int lost = 0;
    double absolute = 0;

    QString summary() const {
        if (!valid) return "No common Sobel support";
        return QString("Gain 1 · %1 px · mean |Δ| %2 · cyan added %3% · magenta lost %4%")
            .arg(valid).arg(absolute / valid, 0, 'f', 2)
            .arg(100.0 * added / valid, 0, 'f', 1).arg(100.0 * lost / valid, 0, 'f', 1);
    }
};

// Grey level per pixel, -1 where transparent. Read once through the scanlines:
// QImage::pixel() per stencil tap froze the window for seconds on a panorama.
struct GreyPlane {
    int width = 0;
    std::vector<int> values;

    explicit GreyPlane(const QImage& source) : width(source.width()) {
        const QImage image = source.convertToFormat(QImage::Format_ARGB32);
        values.resize(static_cast<size_t>(width) * image.height());
        for (int y = 0; y < image.height(); ++y) {
            const auto* row = reinterpret_cast<const QRgb*>(image.constScanLine(y));
            int* out = values.data() + static_cast<size_t>(y) * width;
            for (int x = 0; x < width; ++x) out[x] = qAlpha(row[x]) ? qGray(row[x]) : -1;
        }
    }

    // Normalize the Sobel response of a full vertical step to 255.
    // A transparent neighbour invalidates the entire 3×3 stencil.
    double strength(int x, int y) const {
        const int* up = values.data() + static_cast<size_t>(y - 1) * width + x;
        const int* mid = up + width;
        const int* down = mid + width;
        const int a = up[-1], b = up[0], c = up[1], d = mid[-1], e = mid[0], f = mid[1],
                  g = down[-1], h = down[0], i = down[1];
        if ((a | b | c | d | e | f | g | h | i) < 0) return -1;
        const int gx = (c - a) + 2 * (f - d) + (i - g);
        const int gy = (g - a) + 2 * (h - b) + (i - c);
        return std::sqrt(static_cast<double>(gx) * gx + static_cast<double>(gy) * gy) / 4.0;
    }
};

inline QImage edge_change(const QImage& before, const QImage& after,
                          EdgeStats* stats = nullptr, int display_gain = 2) {
    QImage result(before.size().boundedTo(after.size()), QImage::Format_ARGB32);
    result.fill(Qt::transparent);
    const GreyPlane first(before), second(after);
    EdgeStats totals;
    for (int y = 1; y + 1 < result.height(); ++y) {
        auto* row = reinterpret_cast<QRgb*>(result.scanLine(y));
        for (int x = 1; x + 1 < result.width(); ++x) {
            const double a = first.strength(x, y), b = second.strength(x, y);
            if (a < 0 || b < 0) continue;
            ++totals.valid;
            totals.added += b > a;
            totals.lost += b < a;
            totals.absolute += std::abs(b - a);
            const int v = qBound(0, qRound(display_gain * std::abs(b - a)), 255);
            row[x] = b > a ? qRgb(0, v, v) : qRgb(v, 0, v);
        }
    }
    if (stats) *stats = totals;
    return result;
}

struct SourceFrame {
    QString path;
    QString label;
    FramePose pose;
};

// Linked native-pixel repair views. `adjusted` may be empty when only a warped
// source comparison is available. Inspect still owns swipe, blink and unsigned
// difference; this dialog adds the loupe, linked crops and signed residual.
void compare(QWidget* parent, const std::string& original, const std::string& adjusted,
             const std::string& original_poses, const std::string& adjusted_poses,
             const std::vector<SourceFrame>& sources = {});

}  // namespace rp::dashboard::stitch::repair
