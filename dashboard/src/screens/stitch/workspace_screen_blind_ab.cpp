#include "repair_compare.hpp"
#include "workspace_screen.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QDir>
#include <QFileDialog>
#include <QFileInfo>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPainterPath>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QRandomGenerator>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>

#include <algorithm>
#include <cmath>
#include <queue>

namespace rp::dashboard::stitch {

void StitchWorkspaceWidget::refresh_blind_ab_ui() {
    if (!blind_ab_.active) return;
    ab_title_a_label_->setText(blind_ab_.revealed
                                   ? "Option A — " + QString::fromStdString(blind_ab_.option_a_label())
                                   : "Option A (blind)");
    ab_title_b_label_->setText(blind_ab_.revealed
                                   ? "Option B — " + QString::fromStdString(blind_ab_.option_b_label())
                                   : "Option B (blind)");

    const QImage ia(QString::fromStdString(blind_ab_.option_a_path()));
    const QImage ib(QString::fromStdString(blind_ab_.option_b_path()));
    const int mode = ab_view_combo_->currentIndex();
    const QSize sz(460, 240);

    if (mode == 1) {
        ab_img_a_label_->setVisible(true);
        ab_img_b_label_->setVisible(false);
        if (!ia.isNull()) ab_img_a_label_->setPixmap(QPixmap::fromImage(ia).scaled(sz * 1.4, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    } else if (mode == 2) {
        ab_img_a_label_->setVisible(false);
        ab_img_b_label_->setVisible(true);
        if (!ib.isNull()) ab_img_b_label_->setPixmap(QPixmap::fromImage(ib).scaled(sz * 1.4, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    } else if (mode == 4) {
        ab_img_a_label_->setVisible(true);
        ab_img_b_label_->setVisible(true);
        ab_img_a_label_->setPixmap(QPixmap::fromImage(ia).scaled(sz, Qt::KeepAspectRatio));
        if (ia.isNull() || ib.isNull() || ia.size() != ib.size()) {
            ab_img_b_label_->setText("Signed Sobel needs two aligned images of equal size.");
            return;
        }
        repair::EdgeStats stats;
        const auto residual = repair::edge_change(ia, ib, &stats);
        ab_title_b_label_->setText(ab_title_b_label_->text() + " · " + stats.summary());
        ab_img_b_label_->setPixmap(QPixmap::fromImage(residual).scaled(sz, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    } else if (mode == 3 && !ia.isNull() && !ib.isNull()) {
        ab_img_a_label_->setVisible(true);
        ab_img_b_label_->setVisible(true);
        const QImage a4 = ia.convertToFormat(QImage::Format_RGBA8888);
        const QImage b4 = ib.scaled(a4.size(), Qt::IgnoreAspectRatio, Qt::SmoothTransformation)
                              .convertToFormat(QImage::Format_RGBA8888);
        QImage diff(a4.size(), QImage::Format_RGBA8888);
        for (int y = 0; y < a4.height(); ++y) {
            const uchar* ra = a4.constScanLine(y);
            const uchar* rb = b4.constScanLine(y);
            uchar* rd = diff.scanLine(y);
            for (int x = 0; x < a4.width(); ++x) {
                rd[x * 4 + 0] = static_cast<uchar>(std::min(255, std::abs(ra[x * 4 + 0] - rb[x * 4 + 0]) * 4));
                rd[x * 4 + 1] = static_cast<uchar>(std::min(255, std::abs(ra[x * 4 + 1] - rb[x * 4 + 1]) * 4));
                rd[x * 4 + 2] = static_cast<uchar>(std::min(255, std::abs(ra[x * 4 + 2] - rb[x * 4 + 2]) * 4));
                rd[x * 4 + 3] = 255;
            }
        }
        ab_img_a_label_->setPixmap(QPixmap::fromImage(ia).scaled(sz, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        ab_img_b_label_->setPixmap(QPixmap::fromImage(diff).scaled(sz, Qt::KeepAspectRatio, Qt::SmoothTransformation));
    } else {
        ab_img_a_label_->setVisible(true);
        ab_img_b_label_->setVisible(true);
        if (!ia.isNull()) ab_img_a_label_->setPixmap(QPixmap::fromImage(ia).scaled(sz, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        else ab_img_a_label_->setText("Could not load Option A");
        if (!ib.isNull()) ab_img_b_label_->setPixmap(QPixmap::fromImage(ib).scaled(sz, Qt::KeepAspectRatio, Qt::SmoothTransformation));
        else ab_img_b_label_->setText("Could not load Option B");
    }
}

// ============================================================================
// StitchWorkspaceScreen (rp::dashboard::Screen adapter)
// ============================================================================

rp::dashboard::ScreenDescriptor StitchWorkspaceScreen::descriptor() const {
    return {"stitch-workspace", "Stitch Workspace", "Dataset & Models",
            "ASP Match Graph, Adjustments, Hybrid HITL, Animation Clusters, and Blind A/B"};
}

QWidget* StitchWorkspaceScreen::widget() {
    if (!widget_) widget_ = new StitchWorkspaceWidget();
    return widget_;
}

void StitchWorkspaceScreen::attach(const rp::dashboard::ScreenContext& ctx) {
    ctx_ = ctx;
    if (!widget_) widget_ = new StitchWorkspaceWidget();
    widget_->set_api_client(ctx_.api);
    QObject::connect(widget_, &StitchWorkspaceWidget::inspect_ab_requested, widget_, [this](const QString& target) {
        if (ctx_.navigate) {
            ctx_.navigate(rp::dashboard::parse_navigation_uri(target.toStdString()));
        }
    });
    QObject::connect(widget_, &StitchWorkspaceWidget::open_blind_packs_requested, widget_,
                     [this](const QString& pack_id) {
                         if (!ctx_.navigate) return;
                         std::map<std::string, std::string> params;
                         if (!pack_id.trimmed().isEmpty()) params["pack"] = pack_id.trimmed().toStdString();
                         ctx_.navigate(rp::dashboard::NavigationRequest{"blind", std::move(params)});
                     });
    QObject::connect(widget_, &StitchWorkspaceWidget::status_message, widget_, [this](const QString& msg) {
        if (ctx_.set_status) ctx_.set_status(msg.toStdString());
    });
}

void StitchWorkspaceScreen::on_activated(const rp::dashboard::NavigationRequest& req) {
    if (!widget_) return;
    auto it = req.params.find("path");
    if (it != req.params.end() && !it->second.empty()) {
        widget_->load_workspace(QString::fromStdString(it->second));
    } else {
        widget_->reload_current();
    }
}

void StitchWorkspaceScreen::on_deactivated() {}

}  // namespace rp::dashboard::stitch
