#pragma once

#include <vector>
#include <QDialog>
#include <QFile>
#include <QGridLayout>
#include <QImage>
#include <QJsonArray>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QMessageBox>
#include <QPainter>
#include <QPixmap>
#include <QSlider>

#include <cmath>
#include <string>

namespace rp::dashboard::stitch::repair {

inline QJsonObject poses(const std::string& path) {
    QFile file(QString::fromStdString(path));
    if (path.empty() || !file.open(QFile::ReadOnly)) return {};
    return QJsonDocument::fromJson(file.readAll()).object();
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

inline void compare(QWidget* parent, const std::string& original, const std::string& adjusted,
                    const std::string& original_poses, const std::string& adjusted_poses) {
    const QImage a(QString::fromStdString(original)), b(QString::fromStdString(adjusted));
    const auto p = poses(original_poses)["panorama_origin"].toArray();
    const auto q = poses(adjusted_poses)["panorama_origin"].toArray();
    if (a.isNull() || b.isNull() || p.size() != 2 || q.size() != 2) {
        QMessageBox::information(parent, "Compare pixels",
                                 "Both images and their local panorama origins are needed for alignment.");
        return;
    }
    const QPoint u(qRound(p[0].toDouble()), qRound(p[1].toDouble()));
    const QPoint v(qRound(q[0].toDouble()), qRound(q[1].toDouble()));
    const QRect bounds = QRect(u, a.size()).united(QRect(v, b.size()));
    auto* dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setWindowTitle("Compare repair at native pixels");
    auto* layout = new QGridLayout(dialog);
    auto* x = new QSlider(Qt::Horizontal, dialog);
    auto* y = new QSlider(Qt::Vertical, dialog);
    x->setAccessibleName("World X");
    y->setAccessibleName("World Y");
    y->setInvertedAppearance(true);
    x->setRange(bounds.left(), bounds.right());
    y->setRange(bounds.top(), bounds.bottom());
    x->setValue(bounds.center().x());
    y->setValue(bounds.center().y());
    QList<QLabel*> views;
    for (const auto& title : {"Original", "Repair", "Signed Sobel (display ×2)"}) {
        const int col = static_cast<int>(views.size());
        layout->addWidget(new QLabel(title, dialog), 0, col);
        auto* view = new QLabel(dialog);
        view->setAlignment(Qt::AlignCenter);
        view->setFixedSize(220, 196);
        layout->addWidget(view, 1, col);
        views << view;
    }
    auto* status = new QLabel(dialog);
    layout->addWidget(y, 1, 3);
    layout->addWidget(x, 2, 0, 1, 3);
    layout->addWidget(status, 3, 0, 1, 3);
    auto refresh = [=] {
        const qreal ratio = dialog->devicePixelRatioF();
        QRect crop(QPoint(), views.first()->size() * ratio);
        crop.moveCenter(QPoint(x->value(), y->value()));
        auto patch = [crop](const QImage& image, QPoint origin) {
            // QImage::copy fills out-of-bounds samples with zero. Keep those
            // pixels transparent even for opaque input formats.
            const QRect local = crop.translated(-origin);
            QImage out(crop.size(), QImage::Format_ARGB32);
            out.fill(Qt::transparent);
            const QRect common = image.rect().intersected(local);
            if (!common.isEmpty()) {
                QPainter painter(&out);
                painter.drawImage(common.topLeft() - local.topLeft(), image, common);
            }
            return out;
        };
        const auto left = patch(a, u), right = patch(b, v);
        int i = 0;
        EdgeStats stats;
        for (const auto& image : {left, right, edge_change(left, right, &stats)}) {
            auto pixmap = QPixmap::fromImage(image);
            pixmap.setDevicePixelRatio(ratio);
            views[i++]->setPixmap(pixmap);
        }
        status->setText(QString("Centre (%1, %2)    •    %3")
                            .arg(x->value()).arg(y->value()).arg(stats.summary()));
    };
    QObject::connect(x, &QSlider::valueChanged, dialog, refresh);
    QObject::connect(y, &QSlider::valueChanged, dialog, refresh);
    refresh();
    dialog->show();
}

}  // namespace rp::dashboard::stitch::repair
