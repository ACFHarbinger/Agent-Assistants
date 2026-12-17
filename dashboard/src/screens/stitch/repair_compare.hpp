#pragma once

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

// Difference of edge strengths. Missing neighbours are transparent so a change
// of crop cannot look like a tear. Work on the visible patches only.
inline QImage edge_change(const QImage& before, const QImage& after) {
    QImage result(before.size(), QImage::Format_ARGB32);
    result.fill(Qt::transparent);
    auto strength = [](const QImage& image, int x, int y) {
        const auto left = image.pixel(x - 1, y), right = image.pixel(x + 1, y);
        const auto up = image.pixel(x, y - 1), down = image.pixel(x, y + 1);
        if (!qAlpha(left) || !qAlpha(right) || !qAlpha(up) || !qAlpha(down)) return -1;
        return std::abs(qGray(right) - qGray(left)) + std::abs(qGray(up) - qGray(down));
    };
    for (int y = 1; y + 1 < before.height(); ++y) {
        for (int x = 1; x + 1 < before.width(); ++x) {
            const int a = strength(before, x, y), b = strength(after, x, y);
            if (a < 0 || b < 0) continue;
            const int v = qMin(255, 2 * std::abs(b - a));
            result.setPixel(x, y, b > a ? qRgb(0, v, v) : qRgb(v, 0, v));
        }
    }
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
    for (const auto& title : {"Original", "Repair", "Edge change"}) {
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
        for (const auto& image : {left, right, edge_change(left, right)}) {
            auto pixmap = QPixmap::fromImage(image);
            pixmap.setDevicePixelRatio(ratio);
            views[i++]->setPixmap(pixmap);
        }
        status->setText(QString("Centre (%1, %2)    •    Cyan adds edges    •    Magenta loses edges")
                            .arg(x->value()).arg(y->value()));
    };
    QObject::connect(x, &QSlider::valueChanged, dialog, refresh);
    QObject::connect(y, &QSlider::valueChanged, dialog, refresh);
    refresh();
    dialog->show();
}

}  // namespace rp::dashboard::stitch::repair
