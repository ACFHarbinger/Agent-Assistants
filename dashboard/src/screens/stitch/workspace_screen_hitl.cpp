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

void StitchWorkspaceWidget::refresh_hitl_canvas() {
    if (data_.frames.empty() || hitl_ref_combo_->currentIndex() < 0 || hitl_tgt_combo_->currentIndex() < 0) {
        hitl_canvas_->set_pair(QImage(), 0, 0, 1, QImage(), 0, 0, 1);
        return;
    }
    const int ref_idx = hitl_ref_combo_->currentData().toInt();
    const int tgt_idx = hitl_tgt_combo_->currentData().toInt();
    const WsFrame* rf = nullptr;
    const WsFrame* tf = nullptr;
    for (const auto& f : data_.frames) {
        if (f.index == ref_idx) rf = &f;
        if (f.index == tgt_idx) tf = &f;
    }
    if (!rf || !tf) return;

    auto get_ed = [this](int idx) -> const FrameEdit* {
        auto it = edits_.find(idx);
        return it == edits_.end() ? nullptr : &it->second;
    };
    const FrameEdit* red = get_ed(rf->index);
    const FrameEdit* ted = get_ed(tf->index);

    const double rtx = rf->base_tx + effective_dtx(*rf, red);
    const double rty = rf->base_ty + effective_dty(*rf, red);
    const double rsc = rf->base_scale + effective_dscale(*rf, red);

    const double ttx = tf->base_tx + effective_dtx(*tf, ted);
    const double tty = tf->base_ty + effective_dty(*tf, ted);
    const double tsc = tf->base_scale + effective_dscale(*tf, ted);

    QImage rimg(QString::fromStdString(rf->path));
    QImage timg(QString::fromStdString(tf->path));
    hitl_canvas_->set_pair(rimg, rtx, rty, rsc, timg, ttx, tty, tsc);

    hitl_pose_label_->setText(
        QString("Target #%1 (%2): effective=(%3, %4, scale %5) · delta=(dtx=%6, dty=%7, dscale=%8)")
            .arg(tf->index)
            .arg(QString(effective_enabled(*tf, ted) ? "enabled" : "DISABLED"),
                 QString::number(ttx, 'f', 1),
                 QString::number(tty, 'f', 1),
                 QString::number(tsc, 'f', 3),
                 QString::number(effective_dtx(*tf, ted), 'f', 2),
                 QString::number(effective_dty(*tf, ted), 'f', 2),
                 QString::number(effective_dscale(*tf, ted), 'f', 4)));
    hitl_note_edit_->setText(QString::fromStdString(effective_note(*tf, ted)));
}

// ============================================================================
// Animation Clusters Implementation (pixel-level overlap motion detector)
// ============================================================================

void StitchWorkspaceWidget::analyze_animation_clusters() {
    motion_summaries_.clear();
    cluster_table_->setRowCount(0);

    if (data_.frames.size() < 2) {
        cluster_summary_label_->setText("Need at least 2 frames loaded to analyze animation clusters.");
        cluster_preview_->set_cluster_view(QImage(), QImage(), {}, 0, 0);
        return;
    }

    const int thresh = cluster_thresh_spin_->value();
    constexpr int kBlock = 8;
    int animated_pairs = 0;

    for (size_t i = 0; i + 1 < data_.frames.size(); ++i) {
        const auto& fa = data_.frames[i];
        const auto& fb = data_.frames[i + 1];
        QImage ia(QString::fromStdString(fa.path));
        QImage ib(QString::fromStdString(fb.path));
        if (ia.isNull() || ib.isNull()) continue;
        ia = ia.convertToFormat(QImage::Format_RGBA8888);
        ib = ib.convertToFormat(QImage::Format_RGBA8888);

        auto ed_a_it = edits_.find(fa.index);
        auto ed_b_it = edits_.find(fb.index);
        const double ax = fa.base_tx + effective_dtx(fa, ed_a_it == edits_.end() ? nullptr : &ed_a_it->second);
        const double ay = fa.base_ty + effective_dty(fa, ed_a_it == edits_.end() ? nullptr : &ed_a_it->second);
        const double bx = fb.base_tx + effective_dtx(fb, ed_b_it == edits_.end() ? nullptr : &ed_b_it->second);
        const double by = fb.base_ty + effective_dty(fb, ed_b_it == edits_.end() ? nullptr : &ed_b_it->second);

        const int ox0 = static_cast<int>(std::round(std::max(ax, bx)));
        const int oy0 = static_cast<int>(std::round(std::max(ay, by)));
        const int ox1 = static_cast<int>(std::round(std::min(ax + ia.width(), bx + ib.width())));
        const int oy1 = static_cast<int>(std::round(std::min(ay + ia.height(), by + ib.height())));
        const int ow = ox1 - ox0;
        const int oh = oy1 - oy0;
        if (ow < kBlock || oh < kBlock) continue;

        const int gx = ow / kBlock;
        const int gy = oh / kBlock;
        std::vector<uint8_t> hot(static_cast<size_t>(gx * gy), 0);
        std::vector<double> diff_val(static_cast<size_t>(gx * gy), 0.0);
        int hot_blocks = 0;

        for (int by_i = 0; by_i < gy; ++by_i) {
            for (int bx_i = 0; bx_i < gx; ++bx_i) {
                double sum = 0.0;
                int cnt = 0;
                for (int py = 0; py < kBlock; py += 2) {
                    const int ya = static_cast<int>(std::round(oy0 - ay)) + by_i * kBlock + py;
                    const int yb = static_cast<int>(std::round(oy0 - by)) + by_i * kBlock + py;
                    if (ya < 0 || ya >= ia.height() || yb < 0 || yb >= ib.height()) continue;
                    const uchar* row_a = ia.constScanLine(ya);
                    const uchar* row_b = ib.constScanLine(yb);
                    for (int px = 0; px < kBlock; px += 2) {
                        const int xa = static_cast<int>(std::round(ox0 - ax)) + bx_i * kBlock + px;
                        const int xb = static_cast<int>(std::round(ox0 - bx)) + bx_i * kBlock + px;
                        if (xa < 0 || xa >= ia.width() || xb < 0 || xb >= ib.width()) continue;
                        const int d = (std::abs(row_a[xa * 4 + 0] - row_b[xb * 4 + 0]) +
                                       std::abs(row_a[xa * 4 + 1] - row_b[xb * 4 + 1]) +
                                       std::abs(row_a[xa * 4 + 2] - row_b[xb * 4 + 2])) / 3;
                        sum += d;
                        ++cnt;
                    }
                }
                const double mean_d = cnt > 0 ? sum / cnt : 0.0;
                const size_t idx = static_cast<size_t>(by_i * gx + bx_i);
                diff_val[idx] = mean_d;
                if (mean_d >= thresh) {
                    hot[idx] = 1;
                    ++hot_blocks;
                }
            }
        }

        // Connected-component clustering of hot blocks
        std::vector<uint8_t> vis(hot.size(), 0);
        std::vector<MotionClusterBox> clusters;
        for (int by_i = 0; by_i < gy; ++by_i) {
            for (int bx_i = 0; bx_i < gx; ++bx_i) {
                const size_t start = static_cast<size_t>(by_i * gx + bx_i);
                if (!hot[start] || vis[start]) continue;
                std::queue<std::pair<int, int>> q;
                q.push({bx_i, by_i});
                vis[start] = 1;
                int minx = bx_i, maxx = bx_i, miny = by_i, maxy = by_i;
                int bcnt = 0;
                double dsum = 0.0;
                while (!q.empty()) {
                    auto [cx, cy] = q.front();
                    q.pop();
                    ++bcnt;
                    dsum += diff_val[static_cast<size_t>(cy * gx + cx)];
                    minx = std::min(minx, cx);
                    maxx = std::max(maxx, cx);
                    miny = std::min(miny, cy);
                    maxy = std::max(maxy, cy);
                    static constexpr int kDx[4] = {-1, 1, 0, 0};
                    static constexpr int kDy[4] = {0, 0, -1, 1};
                    for (int k = 0; k < 4; ++k) {
                        const int nx = cx + kDx[k];
                        const int ny = cy + kDy[k];
                        if (nx < 0 || nx >= gx || ny < 0 || ny >= gy) continue;
                        const size_t nidx = static_cast<size_t>(ny * gx + nx);
                        if (hot[nidx] && !vis[nidx]) {
                            vis[nidx] = 1;
                            q.push({nx, ny});
                        }
                    }
                }
                if (bcnt >= 2) {
                    clusters.push_back({
                        minx * kBlock,
                        miny * kBlock,
                        (maxx - minx + 1) * kBlock,
                        (maxy - miny + 1) * kBlock,
                        bcnt,
                        dsum / bcnt,
                    });
                }
            }
        }

        std::sort(clusters.begin(), clusters.end(), [](const auto& a, const auto& b) {
            return a.block_count > b.block_count;
        });

        FramePairMotionSummary s;
        s.frame_a = fa.index;
        s.frame_b = fb.index;
        s.overlap_w = ow;
        s.overlap_h = oh;
        s.moving_pct = (gx * gy > 0) ? (100.0 * hot_blocks / (gx * gy)) : 0.0;
        s.severity = classify_motion_severity(s.moving_pct);
        s.clusters = std::move(clusters);
        if (s.severity == "animated_foreground") ++animated_pairs;
        motion_summaries_.push_back(std::move(s));
    }

    cluster_table_->setRowCount(static_cast<int>(motion_summaries_.size()));
    for (size_t i = 0; i < motion_summaries_.size(); ++i) {
        const auto& s = motion_summaries_[i];
        const int r = static_cast<int>(i);
        auto ro = [](const QString& txt) {
            auto* it = new QTableWidgetItem(txt);
            it->setFlags(it->flags() & ~Qt::ItemIsEditable);
            return it;
        };
        cluster_table_->setItem(r, 0, ro(QString("#%1 ↔ #%2").arg(s.frame_a).arg(s.frame_b)));
        cluster_table_->setItem(r, 1, ro(QString("%1×%2").arg(s.overlap_w).arg(s.overlap_h)));
        cluster_table_->setItem(r, 2, ro(QString::number(s.moving_pct, 'f', 1) + "%"));
        cluster_table_->setItem(r, 3, ro(QString::number(s.clusters.size())));
        cluster_table_->setItem(r, 4, ro(QString::fromStdString(s.severity)));
        const QString largest = s.clusters.empty()
                                    ? "none"
                                    : QString("%1×%2 @ (%3,%4)")
                                          .arg(s.clusters[0].w)
                                          .arg(s.clusters[0].h)
                                          .arg(s.clusters[0].x)
                                          .arg(s.clusters[0].y);
        cluster_table_->setItem(r, 5, ro(largest));
    }

    cluster_summary_label_->setText(
        QString("Analyzed %1 overlapping frame pair(s) (threshold=%2): %3 animated-foreground pair(s).")
            .arg(motion_summaries_.size())
            .arg(thresh)
            .arg(animated_pairs));
    if (!motion_summaries_.empty()) {
        cluster_table_->selectRow(0);
        on_cluster_pair_selected();
    }
}

void StitchWorkspaceWidget::on_cluster_pair_selected() {
    const int row = cluster_table_->currentRow();
    if (row < 0 || static_cast<size_t>(row) >= motion_summaries_.size()) return;
    const auto& s = motion_summaries_[static_cast<size_t>(row)];
    const WsFrame* fa = nullptr;
    const WsFrame* fb = nullptr;
    for (const auto& f : data_.frames) {
        if (f.index == s.frame_a) fa = &f;
        if (f.index == s.frame_b) fb = &f;
    }
    if (!fa || !fb) return;

    QImage ia(QString::fromStdString(fa->path));
    QImage ib(QString::fromStdString(fb->path));
    if (ia.isNull() || ib.isNull()) return;
    ia = ia.convertToFormat(QImage::Format_RGBA8888);
    ib = ib.convertToFormat(QImage::Format_RGBA8888);

    auto ed_a = edits_.find(fa->index);
    auto ed_b = edits_.find(fb->index);
    const double ax = fa->base_tx + effective_dtx(*fa, ed_a == edits_.end() ? nullptr : &ed_a->second);
    const double ay = fa->base_ty + effective_dty(*fa, ed_a == edits_.end() ? nullptr : &ed_a->second);
    const double bx = fb->base_tx + effective_dtx(*fb, ed_b == edits_.end() ? nullptr : &ed_b->second);
    const double by = fb->base_ty + effective_dty(*fb, ed_b == edits_.end() ? nullptr : &ed_b->second);

    const int ox0 = static_cast<int>(std::round(std::max(ax, bx)));
    const int oy0 = static_cast<int>(std::round(std::max(ay, by)));
    const int rel_ax = static_cast<int>(std::round(ox0 - ax));
    const int rel_ay = static_cast<int>(std::round(oy0 - ay));
    const int rel_bx = static_cast<int>(std::round(ox0 - bx));
    const int rel_by = static_cast<int>(std::round(oy0 - by));

    QImage heat(s.overlap_w, s.overlap_h, QImage::Format_RGBA8888);
    heat.fill(Qt::transparent);
    const int thresh = cluster_thresh_spin_->value();
    for (int y = 0; y < s.overlap_h; ++y) {
        const int ya = rel_ay + y;
        const int yb = rel_by + y;
        if (ya < 0 || ya >= ia.height() || yb < 0 || yb >= ib.height()) continue;
        const uchar* ra = ia.constScanLine(ya);
        const uchar* rb = ib.constScanLine(yb);
        uchar* dst = heat.scanLine(y);
        for (int x = 0; x < s.overlap_w; ++x) {
            const int xa = rel_ax + x;
            const int xb = rel_bx + x;
            if (xa < 0 || xa >= ia.width() || xb < 0 || xb >= ib.width()) continue;
            const int d = (std::abs(ra[xa * 4 + 0] - rb[xb * 4 + 0]) +
                           std::abs(ra[xa * 4 + 1] - rb[xb * 4 + 1]) +
                           std::abs(ra[xa * 4 + 2] - rb[xb * 4 + 2])) / 3;
            if (d >= thresh) {
                dst[x * 4 + 0] = 244;
                dst[x * 4 + 1] = 63;
                dst[x * 4 + 2] = 94;
                dst[x * 4 + 3] = static_cast<uchar>(std::min(220, d * 2));
            }
        }
    }
    cluster_preview_->set_cluster_view(ia, heat, s.clusters, rel_ax, rel_ay);
}

void StitchWorkspaceWidget::on_cluster_disable_frame() {
    const int row = cluster_table_->currentRow();
    if (row < 0 || static_cast<size_t>(row) >= motion_summaries_.size()) return;
    const int fb_idx = motion_summaries_[static_cast<size_t>(row)].frame_b;
    edits_[fb_idx].enabled = false;
    edits_[fb_idx].note = "Disabled due to animation cluster";
    rebuild_graph();
    rebuild_table();
    update_validation_ui();
    set_status(QString("Disabled frame #%1 in Adjustments (save & re-run to apply).").arg(fb_idx));
}

void StitchWorkspaceWidget::on_cluster_annotate_frame() {
    const int row = cluster_table_->currentRow();
    if (row < 0 || static_cast<size_t>(row) >= motion_summaries_.size()) return;
    const auto& s = motion_summaries_[static_cast<size_t>(row)];
    edits_[s.frame_b].note =
        QString("motion=%1% (%2 clusters, %3)")
            .arg(s.moving_pct, 0, 'f', 1)
            .arg(s.clusters.size())
            .arg(QString::fromStdString(s.severity))
            .toStdString();
    rebuild_table();
    set_status(QString("Annotated frame #%1 with animation cluster metadata.").arg(s.frame_b));
}

// ============================================================================
// Blind A/B Implementation (randomized A/B + 0-4 ratings + separate vetoes)
// ============================================================================

void StitchWorkspaceWidget::on_ab_browse_x() {
    const QString f = QFileDialog::getOpenFileName(this, "Pick Candidate X Stitch", ab_x_edit_->text(), "Images (*.png *.jpg *.gif)");
    if (!f.isEmpty()) ab_x_edit_->setText(f);
}

void StitchWorkspaceWidget::on_ab_browse_y() {
    const QString f = QFileDialog::getOpenFileName(this, "Pick Candidate Y Stitch", ab_y_edit_->text(), "Images (*.png *.jpg *.gif)");
    if (!f.isEmpty()) ab_y_edit_->setText(f);
}

void StitchWorkspaceWidget::on_ab_find_sibling() {
    const QFileInfo fi(ab_x_edit_->text().trimmed());
    if (!fi.exists()) {
        set_status("Set Candidate X to an existing stitch file first.");
        return;
    }
    const QStringList pngs = fi.dir().entryList({"*.png"}, QDir::Files, QDir::Time);
    for (const QString& name : pngs) {
        const QString full = fi.dir().filePath(name);
        if (full != fi.absoluteFilePath()) {
            ab_y_edit_->setText(full);
            set_status("Found sibling stitch: " + name);
            return;
        }
    }
    set_status("No sibling .png found in " + fi.dir().absolutePath());
}

void StitchWorkspaceWidget::start_blind_ab(const QString& path_x, const QString& path_y,
                                           std::optional<bool> force_swap) {
    ab_x_edit_->setText(path_x);
    ab_y_edit_->setText(path_y);
    const QString lx = QFileInfo(path_x).fileName();
    const QString ly = QFileInfo(path_y).fileName();
    const bool swap = force_swap.has_value() ? *force_swap : (QRandomGenerator::global()->bounded(2) == 1);
    blind_ab_.start(path_x.toStdString(), lx.toStdString(),
                    path_y.toStdString(), ly.toStdString(), swap);
    ab_record_btn_->setEnabled(blind_ab_.active);
    ab_reveal_btn_->setEnabled(blind_ab_.active);
    ab_result_label_->setText(blind_ab_.active
                                  ? "Blind A/B active — identities hidden. Rate Option A & Option B, then click Reveal."
                                  : "Provide two valid image paths to start Blind A/B.");
    refresh_blind_ab_ui();
}

void StitchWorkspaceWidget::on_ab_start_clicked() {
    start_blind_ab(ab_x_edit_->text().trimmed(), ab_y_edit_->text().trimmed());
}

void StitchWorkspaceWidget::on_ab_view_mode_changed() {
    refresh_blind_ab_ui();
}

void StitchWorkspaceWidget::record_blind_ab_rating(const QString& preference, int score_a, int score_b,
                                                   bool a_torn_face, bool a_dup_body,
                                                   bool b_torn_face, bool b_dup_body,
                                                   const QString& note) {
    if (!blind_ab_.active) return;
    BlindAbRating r;
    r.preference = preference.toStdString();
    r.score_a = std::clamp(score_a, 0, 4);
    r.score_b = std::clamp(score_b, 0, 4);
    r.a_torn_face = a_torn_face;
    r.a_duplicated_body = a_dup_body;
    r.b_torn_face = b_torn_face;
    r.b_duplicated_body = b_dup_body;
    r.note = note.toStdString();
    blind_ab_.rating = r;
    ab_result_label_->setText(
        QString("Recorded blind rating: pref=%1 · A=%2/4 (vetoes: %3) · B=%4/4 (vetoes: %5). Click Reveal Identities to unblind.")
            .arg(preference, QString::number(r.score_a),
                 QString((r.a_torn_face || r.a_duplicated_body) ? "YES" : "none"), QString::number(r.score_b),
                 QString((r.b_torn_face || r.b_duplicated_body) ? "YES" : "none")));
    set_status("Blind A/B rating recorded (still blinded).");
}

void StitchWorkspaceWidget::on_ab_record_clicked() {
    record_blind_ab_rating(ab_pref_combo_->currentData().toString(),
                           ab_score_a_spin_->value(), ab_score_b_spin_->value(),
                           ab_a_torn_chk_->isChecked(), ab_a_dup_chk_->isChecked(),
                           ab_b_torn_chk_->isChecked(), ab_b_dup_chk_->isChecked(),
                           ab_note_edit_->text().trimmed());
}

void StitchWorkspaceWidget::reveal_blind_ab() {
    if (!blind_ab_.active) return;
    blind_ab_.revealed = true;
    const QString summary = QString("REVEALED — Option A = %1 | Option B = %2 | Winner = %3")
                                .arg(QString::fromStdString(blind_ab_.option_a_label()),
                                     QString::fromStdString(blind_ab_.option_b_label()),
                                     QString::fromStdString(blind_ab_.winner_identity()));
    blind_history_.push_back(summary.toStdString());
    ab_result_label_->setText(summary);
    refresh_blind_ab_ui();
    set_status(summary);
}

void StitchWorkspaceWidget::on_ab_reveal_clicked() {
    reveal_blind_ab();
}

void StitchWorkspaceWidget::on_ab_open_inspect_clicked() {
    const std::string ax = ab_x_edit_->text().trimmed().toStdString();
    const std::string ay = ab_y_edit_->text().trimmed().toStdString();
    const std::string uri = inspect_local_ab_target(ax, ay);
    if (!uri.empty()) emit inspect_ab_requested(QString::fromStdString(uri));
}

}  // namespace rp::dashboard::stitch
