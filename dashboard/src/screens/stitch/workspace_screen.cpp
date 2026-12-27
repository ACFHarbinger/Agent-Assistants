#include "workspace_screen.hpp"

#include "ui/theme/theme_metrics.hpp"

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


// ============================================================================
// MatchGraphWidget
// ============================================================================

MatchGraphWidget::MatchGraphWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(240, 212);
    setCursor(Qt::PointingHandCursor);
}

void MatchGraphWidget::set_layout_data(const MatchGraphLayout& layout) {
    layout_ = layout;
    setMinimumSize(static_cast<int>(std::ceil(layout_.width)),
                   static_cast<int>(std::ceil(layout_.height)));
    resize(minimumSize());
    update();
}

QSize MatchGraphWidget::sizeHint() const {
    return QSize(static_cast<int>(std::ceil(layout_.width)),
                 static_cast<int>(std::ceil(layout_.height)));
}

void MatchGraphWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), palette().window());

    const QColor panel_bg = palette().window().color();
    const QColor col_ok(46, 160, 67);
    const QColor col_warn(210, 153, 34);
    const QColor col_muted(130, 130, 140);
    const QColor col_danger(218, 54, 51);
    const QColor col_text = palette().windowText().color();

    for (const auto& e : layout_.edges) {
        const QColor colour = e.disabled ? col_muted : (e.weak ? col_warn : col_ok);
        QPen pen(colour, e.weak ? 2.5 : 1.8);
        if (e.disabled || !e.valid) pen.setStyle(Qt::DashLine);
        p.setOpacity(e.disabled ? 0.5 : 0.95);
        p.setPen(pen);
        p.setBrush(Qt::NoBrush);

        QPainterPath path;
        path.moveTo(e.x1, e.y1);
        path.quadTo(e.ctrl_x, e.ctrl_y, e.x2, e.y2);
        p.drawPath(path);

        p.setOpacity(1.0);
        const QString lbl = QString::fromStdString(e.label);
        const QFontMetrics fm(p.font());
        const QRect text_rect = fm.boundingRect(lbl);
        const QPointF center(e.ctrl_x, e.label_y);
        const QRectF halo(center.x() - text_rect.width() * 0.5 - 4.0,
                          center.y() - text_rect.height() + 1.0,
                          text_rect.width() + 8.0,
                          text_rect.height() + 2.0);
        p.fillRect(halo, panel_bg);
        p.setPen(colour);
        p.drawText(halo, Qt::AlignCenter, lbl);
    }

    p.setOpacity(1.0);
    for (const auto& n : layout_.nodes) {
        p.setBrush(palette().base());
        p.setPen(QPen(n.enabled ? col_text : col_danger, 2.0));
        p.drawEllipse(QPointF(n.cx, n.cy), n.radius, n.radius);

        p.setPen(col_text);
        p.drawText(QRectF(n.cx - n.radius, n.cy - n.radius, n.radius * 2.0, n.radius * 2.0),
                   Qt::AlignCenter, QString::number(n.index));
        p.setPen(col_muted);
        p.drawText(QRectF(n.cx - 56.0, n.cy + n.radius + 4.0, 112.0, 20.0),
                   Qt::AlignHCenter | Qt::AlignTop, QString::fromStdString(n.label));
    }
}

void MatchGraphWidget::mousePressEvent(QMouseEvent* event) {
    const QPointF pt = event->position();
    double best_dist = 24.0;
    std::string hit_key;
    for (const auto& e : layout_.edges) {
        const double dx = pt.x() - e.ctrl_x;
        const double dy = pt.y() - e.apex_y;
        const double dist = std::hypot(dx, dy);
        if (dist < best_dist) {
            best_dist = dist;
            hit_key = e.key;
        }
    }
    if (!hit_key.empty()) {
        emit edge_toggled(QString::fromStdString(hit_key));
    }
    QWidget::mousePressEvent(event);
}

// ============================================================================
// HitlOverlayWidget (Hybrid HITL interactive overlap & drag-nudge canvas)
// ============================================================================

HitlOverlayWidget::HitlOverlayWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(460, 300);
    setCursor(Qt::OpenHandCursor);
}

void HitlOverlayWidget::set_pair(const QImage& ref_img, double ref_tx, double ref_ty, double ref_scale,
                                 const QImage& tgt_img, double tgt_tx, double tgt_ty, double tgt_scale) {
    ref_img_ = ref_img;
    ref_tx_ = ref_tx;
    ref_ty_ = ref_ty;
    ref_scale_ = std::max(0.05, ref_scale);
    tgt_img_ = tgt_img;
    tgt_tx_ = tgt_tx;
    tgt_ty_ = tgt_ty;
    tgt_scale_ = std::max(0.05, tgt_scale);
    update();
}

void HitlOverlayWidget::set_blend_mode(BlendMode mode) {
    blend_ = mode;
    update();
}

void HitlOverlayWidget::set_alpha(double alpha) {
    alpha_ = std::clamp(alpha, 0.05, 0.95);
    update();
}

void HitlOverlayWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    p.fillRect(rect(), QColor(20, 18, 26));

    if (ref_img_.isNull() && tgt_img_.isNull()) {
        p.setPen(QColor(170, 165, 180));
        p.drawText(rect(), Qt::AlignCenter,
                   "Load an ASP stitch workspace to interactively inspect and nudge overlapping frames.");
        return;
    }

    const double rx0 = ref_tx_;
    const double ry0 = ref_ty_;
    const double rw = ref_img_.isNull() ? 0.0 : ref_img_.width() * ref_scale_;
    const double rh = ref_img_.isNull() ? 0.0 : ref_img_.height() * ref_scale_;

    const double tx0 = tgt_tx_;
    const double ty0 = tgt_ty_;
    const double tw = tgt_img_.isNull() ? 0.0 : tgt_img_.width() * tgt_scale_;
    const double th = tgt_img_.isNull() ? 0.0 : tgt_img_.height() * tgt_scale_;

    const double min_x = std::min(rx0, tx0);
    const double min_y = std::min(ry0, ty0);
    const double max_x = std::max(rx0 + rw, tx0 + tw);
    const double max_y = std::max(ry0 + rh, ty0 + th);
    const double span_w = std::max(1.0, max_x - min_x);
    const double span_h = std::max(1.0, max_y - min_y);

    const double pad = 16.0;
    const double avail_w = std::max(1.0, width() - pad * 2.0);
    const double avail_h = std::max(1.0, height() - pad * 2.0);
    const double fit = std::min(avail_w / span_w, avail_h / span_h);
    last_scale_fit_ = std::max(0.01, fit);

    const double ox = (width() - span_w * fit) * 0.5 - min_x * fit;
    const double oy = (height() - span_h * fit) * 0.5 - min_y * fit;

    const QRectF ref_rect(ox + rx0 * fit, oy + ry0 * fit, rw * fit, rh * fit);
    const QRectF tgt_rect(ox + tx0 * fit, oy + ty0 * fit, tw * fit, th * fit);

    if (!ref_img_.isNull()) {
        p.setOpacity(1.0);
        p.drawImage(ref_rect, ref_img_);
        p.setPen(QPen(QColor(88, 166, 255), 1.5, Qt::DashLine));
        p.setBrush(Qt::NoBrush);
        p.drawRect(ref_rect);
    }

    if (!tgt_img_.isNull()) {
        if (blend_ == BlendMode::Difference) {
            p.setCompositionMode(QPainter::CompositionMode_Difference);
            p.setOpacity(1.0);
            p.drawImage(tgt_rect, tgt_img_);
            p.setCompositionMode(QPainter::CompositionMode_SourceOver);
        } else if (blend_ == BlendMode::Checkerboard) {
            p.save();
            QPainterPath clip;
            const int cell = 32;
            for (int y = static_cast<int>(tgt_rect.top()); y < static_cast<int>(tgt_rect.bottom()); y += cell) {
                for (int x = static_cast<int>(tgt_rect.left()); x < static_cast<int>(tgt_rect.right()); x += cell) {
                    if ((((x - static_cast<int>(tgt_rect.left())) / cell) +
                         ((y - static_cast<int>(tgt_rect.top())) / cell)) % 2 == 0) {
                        clip.addRect(x, y, cell, cell);
                    }
                }
            }
            p.setClipPath(clip);
            p.setOpacity(1.0);
            p.drawImage(tgt_rect, tgt_img_);
            p.restore();
        } else {
            p.setOpacity(alpha_);
            p.drawImage(tgt_rect, tgt_img_);
        }
        p.setOpacity(1.0);
        p.setPen(QPen(QColor(245, 158, 11), 2.0));
        p.setBrush(Qt::NoBrush);
        p.drawRect(tgt_rect);
    }

    p.setOpacity(1.0);
    p.setPen(QColor(220, 220, 230));
    p.drawText(QRectF(10, 6, width() - 20, 22), Qt::AlignLeft | Qt::AlignVCenter,
               "Drag orange target frame to nudge dtx/dty · Blue dashed = Reference · Orange = Target");
}

void HitlOverlayWidget::mousePressEvent(QMouseEvent* event) {
    if (event->button() == Qt::LeftButton && !tgt_img_.isNull()) {
        dragging_ = true;
        last_pos_ = event->position();
        setCursor(Qt::ClosedHandCursor);
    }
    QWidget::mousePressEvent(event);
}

void HitlOverlayWidget::mouseMoveEvent(QMouseEvent* event) {
    if (dragging_) {
        const QPointF delta = event->position() - last_pos_;
        last_pos_ = event->position();
        const double dx_px = delta.x() / last_scale_fit_;
        const double dy_px = delta.y() / last_scale_fit_;
        if (std::abs(dx_px) > 0.05 || std::abs(dy_px) > 0.05) {
            emit nudged_delta(dx_px, dy_px);
        }
    }
    QWidget::mouseMoveEvent(event);
}

void HitlOverlayWidget::mouseReleaseEvent(QMouseEvent* event) {
    if (dragging_) {
        dragging_ = false;
        setCursor(Qt::OpenHandCursor);
    }
    QWidget::mouseReleaseEvent(event);
}

// ============================================================================
// ClusterPreviewWidget (Animation Clusters overlap & motion cluster boxes)
// ============================================================================

ClusterPreviewWidget::ClusterPreviewWidget(QWidget* parent) : QWidget(parent) {
    setMinimumSize(420, 260);
}

void ClusterPreviewWidget::set_cluster_view(const QImage& base_img, const QImage& diff_overlay,
                                            const std::vector<MotionClusterBox>& clusters,
                                            int overlap_x, int overlap_y) {
    base_img_ = base_img;
    diff_overlay_ = diff_overlay;
    clusters_ = clusters;
    overlap_x_ = overlap_x;
    overlap_y_ = overlap_y;
    update();
}

void ClusterPreviewWidget::paintEvent(QPaintEvent* /*event*/) {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, true);
    p.fillRect(rect(), QColor(20, 18, 26));

    if (base_img_.isNull()) {
        p.setPen(QColor(170, 165, 180));
        p.drawText(rect(), Qt::AlignCenter,
                   "Select an analyzed frame pair to inspect foreground motion / animation clusters.");
        return;
    }

    const double pad = 12.0;
    const double fit = std::min((width() - pad * 2.0) / std::max(1, base_img_.width()),
                                (height() - pad * 2.0) / std::max(1, base_img_.height()));
    const double dw = base_img_.width() * fit;
    const double dh = base_img_.height() * fit;
    const double ox = (width() - dw) * 0.5;
    const double oy = (height() - dh) * 0.5;

    p.drawImage(QRectF(ox, oy, dw, dh), base_img_);

    if (!diff_overlay_.isNull()) {
        p.setOpacity(0.55);
        p.drawImage(QRectF(ox + overlap_x_ * fit, oy + overlap_y_ * fit,
                           diff_overlay_.width() * fit, diff_overlay_.height() * fit),
                    diff_overlay_);
        p.setOpacity(1.0);
    }

    p.setPen(QPen(QColor(244, 63, 94), 2.0));
    p.setBrush(QColor(244, 63, 94, 42));
    for (size_t i = 0; i < clusters_.size(); ++i) {
        const auto& c = clusters_[i];
        const QRectF r(ox + (overlap_x_ + c.x) * fit,
                       oy + (overlap_y_ + c.y) * fit,
                       c.w * fit, c.h * fit);
        p.drawRect(r);
        p.drawText(r.topLeft() + QPointF(3, 13),
                   QString("C%1 (%2×%3)").arg(i + 1).arg(c.w).arg(c.h));
    }
}

// ============================================================================
// StitchWorkspaceWidget
// ============================================================================

StitchWorkspaceWidget::StitchWorkspaceWidget(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    ui::theme_gaps(this, root, "space_sm", {"space_md"});

    // --- Shared top Load bar. Tab 6 hides this so labelling does not need a panorama. ---
    panorama_bar_ = new QWidget(this);
    panorama_bar_->setObjectName("stitchPanoramaBar");
    auto* panorama_layout = new QVBoxLayout(panorama_bar_);
    panorama_layout->setContentsMargins(0, 0, 0, 0);
    auto* load_row = new QHBoxLayout();
    path_edit_ = new QLineEdit(panorama_bar_);
    path_edit_->setPlaceholderText("/path/to/name_stitch1.png (ASP panorama or sidecar .json)");
    auto* browse_btn = new QPushButton("Browse…", panorama_bar_);
    auto* load_btn = new QPushButton("Load", panorama_bar_);
    load_row->addWidget(path_edit_, 1);
    load_row->addWidget(browse_btn);
    load_row->addWidget(load_btn);
    panorama_layout->addLayout(load_row);

    summary_label_ = new QLabel(
        "Load an ASP stitched panorama to inspect Match Graph, Adjustments, Hybrid HITL, Animation Clusters, and Blind A/B.",
        panorama_bar_);
    summary_label_->setWordWrap(true);
    panorama_layout->addWidget(summary_label_);
    root->addWidget(panorama_bar_);

    // Keep this outside the tabs so the warning also appears on the match graph.
    unapplied_edges_label_ = new QLabel("Edge disables saved. The panorama still uses the previous graph.", this);
    unapplied_edges_label_->setObjectName("stitchUnappliedEdges");
    unapplied_edges_label_->setWordWrap(true);
    unapplied_edges_label_->hide();
    root->addWidget(unapplied_edges_label_);

    // --- 5 ASP Feature Tabs ---
    tabs_ = new QTabWidget(this);
    build_match_graph_tab();
    build_adjustments_tab();
    build_hitl_tab();
    build_clusters_tab();
    build_blind_ab_tab();
    root->addWidget(tabs_, 1);

    status_label_ = new QLabel(this);
    status_label_->setWordWrap(true);
    root->addWidget(status_label_);
    status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
    root->insertWidget(0, status_strip_);
    connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
            [this] { load_workspace(path_edit_->text()); });

    connect(browse_btn, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_browse_output);
    connect(load_btn, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_load_clicked);
    connect(tabs_, &QTabWidget::currentChanged, this, [this](int) { sync_panorama_chrome(); });
    sync_panorama_chrome();
}

void StitchWorkspaceWidget::sync_panorama_chrome() {
    const bool labeler = tabs_ && pan_labeler_ && tabs_->currentWidget() == pan_labeler_;
    if (panorama_bar_) panorama_bar_->setVisible(!labeler);
    if (status_strip_) status_strip_->setVisible(!labeler);
    if (status_label_) status_label_->setVisible(!labeler);
    // The labeler is wider than most windows. Only while it is open may it widen the page, or it
    // pushes Browse and Load off the edge of the other tabs.
    if (pan_labeler_) {
        pan_labeler_->setSizePolicy(labeler ? QSizePolicy::Preferred : QSizePolicy::Ignored,
                                    QSizePolicy::Preferred);
    }
    if (labeler && pan_labeler_) pan_labeler_->setFocus(Qt::TabFocusReason);
}

void StitchWorkspaceWidget::build_match_graph_tab() {
    auto* page = new QWidget(tabs_);
    auto* layout = new QVBoxLayout(page);

    auto* graph_box = new QGroupBox("Pairwise Match Graph (click an edge apex to disable/enable)", page);
    auto* graph_layout = new QVBoxLayout(graph_box);
    graph_scroll_ = new QScrollArea(graph_box);
    graph_scroll_->setWidgetResizable(false);
    graph_scroll_->setMinimumHeight(230);
    graph_widget_ = new MatchGraphWidget(graph_scroll_);
    graph_scroll_->setWidget(graph_widget_);
    graph_layout->addWidget(graph_scroll_);
    layout->addWidget(graph_box, 3);

    auto* edge_box = new QGroupBox("Edge Diagnostics (inliers / outliers / residuals)", page);
    auto* edge_layout = new QVBoxLayout(edge_box);
    edges_table_ = new QTableWidget(0, 8, edge_box);
    edges_table_->setHorizontalHeaderLabels(
        {"Pair", "Span", "Source", "NCC Peak", "PSR", "Residual (px)", "Verdict", "Enabled"});
    edges_table_->verticalHeader()->setVisible(false);
    edges_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    edges_table_->horizontalHeader()->setStretchLastSection(true);
    edge_layout->addWidget(edges_table_);
    layout->addWidget(edge_box, 2);

    connect(graph_widget_, &MatchGraphWidget::edge_toggled, this, &StitchWorkspaceWidget::on_edge_toggled);
    connect(edges_table_, &QTableWidget::cellChanged, this, &StitchWorkspaceWidget::on_edge_table_changed);

    tabs_->addTab(page, "1. Match Graph");
}

}  // namespace rp::dashboard::stitch
