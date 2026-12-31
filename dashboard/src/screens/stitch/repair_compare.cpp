#include "repair_compare.hpp"

#include <QComboBox>
#include <QDialog>
#include <QGridLayout>
#include <QLabel>
#include <QMessageBox>
#include <QMouseEvent>
#include <QPixmap>
#include <QSlider>

#include <functional>

namespace rp::dashboard::stitch::repair {
namespace {

class PatchLabel : public QLabel {
  public:
    using QLabel::QLabel;
    QRect world_crop;
    std::function<void(QPoint)> picked;

  protected:
    void mousePressEvent(QMouseEvent* event) override {
        if (!picked || event->button() != Qt::LeftButton) {
            QLabel::mousePressEvent(event);
            return;
        }
        const qreal ratio = devicePixelRatioF();
        const QPoint local(qRound(event->position().x() * ratio),
                           qRound(event->position().y() * ratio));
        picked(world_crop.topLeft() + local);
    }
};

void show_native(QLabel* view, const QImage& image, qreal ratio) {
    auto pixmap = QPixmap::fromImage(image);
    pixmap.setDevicePixelRatio(ratio);
    view->setPixmap(pixmap);
}

}  // namespace

void compare(QWidget* parent, const std::string& original, const std::string& adjusted,
             const std::string& original_poses, const std::string& adjusted_poses,
             const std::vector<SourceFrame>& sources) {
    const QImage output(QString::fromStdString(original));
    const QImage repair(QString::fromStdString(adjusted));
    const auto original_doc = poses(original_poses);
    const auto adjusted_doc = poses(adjusted_poses);
    const bool have_repair = !repair.isNull() && has_origin(original_doc) && has_origin(adjusted_doc);
    const bool have_source = !output.isNull() && has_origin(original_doc) && !sources.empty();
    if (output.isNull() || !has_origin(original_doc) || (!have_repair && !have_source)) {
        QMessageBox::information(parent, "Compare pixels",
                                 "The output, its panorama origin, and either a repair or a source frame are needed.");
        return;
    }

    const QPoint origin_a = origin_of(original_doc);
    const QPoint origin_b = have_repair ? origin_of(adjusted_doc) : origin_a;
    QRect bounds = QRect(origin_a, output.size());
    if (have_repair) bounds = bounds.united(QRect(origin_b, repair.size()));

    auto* dialog = new QDialog(parent);
    dialog->setAttribute(Qt::WA_DeleteOnClose);
    dialog->setObjectName("stitchRepairCompare");
    dialog->setWindowTitle("Compare repair at native pixels");
    auto* layout = new QGridLayout(dialog);

    auto* mode = new QComboBox(dialog);
    mode->setObjectName("stitchRepairMode");
    if (have_repair) mode->addItem("Original vs repair", 0);
    if (have_source) mode->addItem("Output vs warped source", 1);
    auto* frame = new QComboBox(dialog);
    frame->setObjectName("stitchRepairFrame");
    for (const auto& source : sources) frame->addItem(source.label, source.path);
    frame->setVisible(have_source);
    layout->addWidget(mode, 0, 0, 1, 2);
    layout->addWidget(frame, 0, 2);

    auto* x = new QSlider(Qt::Horizontal, dialog);
    auto* y = new QSlider(Qt::Vertical, dialog);
    x->setObjectName("stitchRepairX");
    y->setObjectName("stitchRepairY");
    x->setAccessibleName("World X");
    y->setAccessibleName("World Y");
    y->setInvertedAppearance(true);
    x->setRange(bounds.left(), bounds.right());
    y->setRange(bounds.top(), bounds.bottom());
    x->setValue(bounds.center().x());
    y->setValue(bounds.center().y());

    QList<PatchLabel*> views;
    QList<QLabel*> titles;
    QList<QLabel*> loupes;
    for (int col = 0; col < 3; ++col) {
        auto* title = new QLabel(dialog);
        titles << title;
        layout->addWidget(title, 1, col);
        auto* view = new PatchLabel(dialog);
        view->setAlignment(Qt::AlignCenter);
        view->setFixedSize(220, 196);
        view->setObjectName(QString("stitchRepairView%1").arg(col));
        view->setCursor(Qt::CrossCursor);
        layout->addWidget(view, 2, col);
        views << view;
        auto* loupe = new QLabel(dialog);
        loupe->setAlignment(Qt::AlignCenter);
        loupe->setFixedSize(kLoupeSpan * kLoupeScale, kLoupeSpan * kLoupeScale);
        loupe->setObjectName(QString("stitchRepairLoupe%1").arg(col));
        layout->addWidget(loupe, 3, col);
        loupes << loupe;
    }
    auto* status = new QLabel(dialog);
    status->setObjectName("stitchRepairStatus");
    layout->addWidget(y, 2, 3);
    layout->addWidget(x, 4, 0, 1, 3);
    layout->addWidget(status, 5, 0, 1, 3);

    auto refresh = [=] {
        const bool source_mode = mode->currentData().toInt() == 1;
        const qreal ratio = dialog->devicePixelRatioF();
        QRect crop(QPoint(), views.first()->size() * ratio);
        crop.moveCenter(QPoint(x->value(), y->value()));

        QImage left, right;
        if (source_mode) {
            titles[0]->setText("Warped source");
            titles[1]->setText("Output");
            titles[2]->setText("Signed Sobel vs source (display ×2)");
            const int idx = frame->currentIndex();
            if (idx >= 0 && idx < static_cast<int>(sources.size())) {
                const auto& src = sources[static_cast<size_t>(idx)];
                const QImage warped = warp_source_frame(QImage(src.path), src.pose, origin_a, output.size());
                left = native_crop(warped, origin_a, crop);
            }
            right = native_crop(output, origin_a, crop);
        } else {
            titles[0]->setText("Original");
            titles[1]->setText("Repair");
            titles[2]->setText("Signed Sobel (display ×2)");
            left = native_crop(output, origin_a, crop);
            right = native_crop(repair, origin_b, crop);
        }

        EdgeStats stats;
        const QImage residual = edge_change(left, right, &stats);
        const QImage shown[3] = {left, right, residual};
        for (int i = 0; i < 3; ++i) {
            views[i]->world_crop = crop;
            show_native(views[i], shown[i], ratio);
            const QPoint centre_in_crop = QPoint(x->value(), y->value()) - crop.topLeft();
            show_native(loupes[i], magnify_nearest(native_loupe(shown[i], centre_in_crop)), ratio);
        }
        status->setText(QString("Centre (%1, %2)    •    %3")
                            .arg(x->value()).arg(y->value()).arg(stats.summary()));
    };

    auto jump = [=](QPoint world) {
        x->setValue(world.x());
        y->setValue(world.y());
    };
    for (auto* view : views) view->picked = jump;

    QObject::connect(x, &QSlider::valueChanged, dialog, refresh);
    QObject::connect(y, &QSlider::valueChanged, dialog, refresh);
    QObject::connect(mode, &QComboBox::currentIndexChanged, dialog, [=] {
        frame->setVisible(have_source && mode->currentData().toInt() == 1);
        refresh();
    });
    QObject::connect(frame, &QComboBox::currentIndexChanged, dialog, refresh);
    frame->setVisible(have_source && mode->currentData().toInt() == 1);
    refresh();
    dialog->show();
}

}  // namespace rp::dashboard::stitch::repair
