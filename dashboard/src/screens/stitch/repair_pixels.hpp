#pragma once

#include <QImage>
#include <QPainter>
#include <QPoint>
#include <QRect>
#include <QSize>
#include <QtGlobal>

#include <cmath>

namespace rp::dashboard::stitch::repair {

constexpr int kLoupeSpan = 15;
constexpr int kLoupeScale = 4;

struct FramePose {
    double tx = 0;
    double ty = 0;
    double scale = 1;
};

// Native-pixel crop. Out-of-bounds samples stay transparent.
inline QImage native_crop(const QImage& image, QPoint origin, const QRect& world_crop) {
    const QRect local = world_crop.translated(-origin);
    QImage out(world_crop.size(), QImage::Format_ARGB32);
    out.fill(Qt::transparent);
    if (image.isNull()) return out;
    const QRect common = image.rect().intersected(local);
    if (!common.isEmpty()) {
        QPainter painter(&out);
        painter.drawImage(common.topLeft() - local.topLeft(), image, common);
    }
    return out;
}

// Square of native pixels around `centre`. The returned image is unscaled.
inline QImage native_loupe(const QImage& image, QPoint centre, int span = kLoupeSpan) {
    QRect crop(QPoint(), QSize(span, span));
    crop.moveCenter(centre);
    return native_crop(image, QPoint(), crop);
}

inline QImage magnify_nearest(const QImage& crop, int scale = kLoupeScale) {
    if (crop.isNull() || scale < 1) return {};
    return crop.scaled(crop.size() * scale, Qt::IgnoreAspectRatio, Qt::FastTransformation);
}

// Warp a source frame onto the panorama canvas with the compositor's
// centre-based pose: canvas = centre + (frame - centre) / scale + t.
// `origin` is the world coordinate of panorama pixel (0, 0). Nearest-neighbour
// keeps native source pixels intact for the signed residual.
inline QImage warp_source_frame(const QImage& frame, FramePose pose, QPoint origin, QSize canvas) {
    QImage out(canvas, QImage::Format_ARGB32);
    out.fill(Qt::transparent);
    if (frame.isNull() || canvas.isEmpty() || !(pose.scale > 0) || !std::isfinite(pose.scale) ||
        !std::isfinite(pose.tx) || !std::isfinite(pose.ty)) {
        return out;
    }
    const QImage src = frame.convertToFormat(QImage::Format_ARGB32);
    const double cx = (src.width() - 1) * 0.5;
    const double cy = (src.height() - 1) * 0.5;
    for (int py = 0; py < canvas.height(); ++py) {
        auto* row = reinterpret_cast<QRgb*>(out.scanLine(py));
        const double world_y = origin.y() + py;
        const double fy = cy + pose.scale * (world_y - cy - pose.ty);
        const int sy = qRound(fy);
        if (sy < 0 || sy >= src.height()) continue;
        const auto* src_row = reinterpret_cast<const QRgb*>(src.constScanLine(sy));
        for (int px = 0; px < canvas.width(); ++px) {
            const double world_x = origin.x() + px;
            const double fx = cx + pose.scale * (world_x - cx - pose.tx);
            const int sx = qRound(fx);
            if (sx < 0 || sx >= src.width()) continue;
            row[px] = src_row[sx];
        }
    }
    return out;
}

}  // namespace rp::dashboard::stitch::repair
