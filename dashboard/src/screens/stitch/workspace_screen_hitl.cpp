#include <QSaveFile>
#include "workspace_screen.hpp"
#include "ui/frame/layout_store.hpp"

#include <QCryptographicHash>
#include <QDateTime>
#include <QFile>
#include <QJsonArray>
#include <QLockFile>
#include <QUuid>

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

QString StitchWorkspaceWidget::blind_ratings_path() {
    return common::LayoutStore::make_settings()->fileName() + ".stitch-ratings.jsonl";
}

static QString image_digest(const QString& path) {
    QFile file(path);
    QCryptographicHash hash(QCryptographicHash::Sha256);
    if (!file.open(QIODevice::ReadOnly) || !hash.addData(&file)) return {};
    return QString::fromLatin1(hash.result().toHex());
}

void StitchWorkspaceWidget::start_blind_ab(const QString& path_x, const QString& path_y,
                                           std::optional<bool> force_swap) {
    ab_x_edit_->setText(path_x);
    ab_y_edit_->setText(path_y);
    QString lx = QFileInfo(path_x).fileName();
    QString ly = QFileInfo(path_y).fileName();
    bool swap = force_swap.value_or(QRandomGenerator::global()->bounded(2) == 1);
    ab_identity_ = {{"session_id", "manual"}, {"case_id", "manual"}};
    const bool was_pack = ab_revision_edit_->isReadOnly();
    ab_revision_edit_->setReadOnly(false);
    QString error;
    // The exported pack is already randomized. Preserve its displayed sides and
    // verify both files before attributing any judgment to its private method key.
    const auto dir = QFileInfo(path_x).dir();
    QFile key(dir.filePath("../ab_key.json"));
    if (dir.dirName() == "pairs" && key.exists()) {
        const QString id = lx.left(lx.size() - 6);
        if (!key.open(QIODevice::ReadOnly) || QFileInfo(path_y).dir() != dir ||
            !((lx == id + "_A.png" && ly == id + "_B.png") ||
              (lx == id + "_B.png" && ly == id + "_A.png"))) {
            error = "Choose both images from one exported A/B case.";
        } else {
            const auto doc = QJsonDocument::fromJson(key.readAll()).object();
            const auto row = doc["mapping"].toObject()[id].toObject();
            swap = lx.endsWith("_B.png");
            ab_identity_ = {{"session_id", doc["session_id"]}, {"case_id", id},
                            {"candidate_method", doc["candidate_method"]},
                            {"A_sha256", row["A_sha256"]}, {"B_sha256", row["B_sha256"]}};
            lx = row[swap ? "B" : "A"].toString();
            ly = row[swap ? "A" : "B"].toString();
            ab_revision_edit_->setText(doc["revision"].toString());
            ab_revision_edit_->setReadOnly(true);
            if (lx.isEmpty() || ly.isEmpty() || doc["revision"].toString().isEmpty() ||
                row["A_sha256"].toString().isEmpty() || row["B_sha256"].toString().isEmpty())
                error = "Regenerate this pack with output digests and revision information.";
        }
    } else if (was_pack) {
        ab_revision_edit_->setText("unversioned");
    }
    blind_ab_.start(path_x.toStdString(), lx.toStdString(), path_y.toStdString(), ly.toStdString(), swap);
    for (const QString& side : {QString("A"), QString("B")}) {
        const auto path = QString::fromStdString(side == "A" ? blind_ab_.option_a_path() : blind_ab_.option_b_path());
        const auto digest = image_digest(path);
        if (error.isEmpty() && (digest.isEmpty() || QImage(path).isNull() ||
            digest != ab_identity_.value(side + "_sha256").toString(digest)))
            error = "A comparison image is unavailable or changed. Check both images and restart.";
        ab_identity_[side + "_sha256"] = digest;
    }
    blind_ab_.active = error.isEmpty();
    ab_img_a_label_->clear();
    ab_img_b_label_->clear();
    ab_severity_a_->setCurrentIndex(0);
    ab_severity_b_->setCurrentIndex(0);
    ab_pref_combo_->setCurrentIndex(0);
    ab_score_a_spin_->setValue(-1);
    ab_score_b_spin_->setValue(-1);
    for (auto* check : {ab_a_torn_chk_, ab_a_dup_chk_, ab_b_torn_chk_, ab_b_dup_chk_, ab_a_seam_chk_, ab_b_seam_chk_})
        check->setChecked(false);
    ab_note_edit_->clear();
    ab_record_btn_->setEnabled(blind_ab_.active);
    ab_reveal_btn_->setEnabled(false);
    ab_result_label_->setText(blind_ab_.active ? "Blind A/B active. Score both images and choose a preference." : error);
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
    if (blind_ab_.revealed) return;
    if (score_a < 0 || score_a > 4 || score_b < 0 || score_b > 4 ||
        (preference != "A" && preference != "B" && preference != "tie") ||
        ab_reviewer_edit_->text().trimmed().isEmpty() || ab_revision_edit_->text().trimmed().isEmpty()) {
        ab_result_label_->setText("Enter reviewer, revision, preference and both scores.");
        return;
    }
    const auto pair_id = QUuid::createUuid().toString(QUuid::WithoutBraces);
    const auto timestamp = QDateTime::currentMSecsSinceEpoch();
    QByteArray payload;
    for (const QString& side : {QString("A"), QString("B")}) {
        const bool a = side == "A";
        const bool x = a != blind_ab_.swapped;
        const auto path = QString::fromStdString(a ? blind_ab_.option_a_path() : blind_ab_.option_b_path());
        const auto digest = image_digest(path);
        if (digest.isEmpty() || digest != ab_identity_[side + "_sha256"].toString()) {
            ab_result_label_->setText("Image changed. Restart the comparison before recording.");
            return;
        }
        const bool pack = ab_identity_.contains("candidate_method");
        const auto method = pack ? QString::fromStdString(a ? blind_ab_.option_a_label() : blind_ab_.option_b_label())
                                 : QString(x ? "manual_x" : "manual_y");
        const bool candidate = pack ? method == ab_identity_["candidate_method"].toString() : x;
        const bool torn = a ? a_torn_face : b_torn_face;
        const bool dup = a ? a_dup_body : b_dup_body;
        const bool seam = (a ? ab_a_seam_chk_ : ab_b_seam_chk_)->isChecked();
        QJsonArray vetoes;
        if (torn) vetoes.append("torn_face");
        if (dup) vetoes.append("duplicated_body");
        const QJsonObject flags{{"torn_face", torn}, {"duplicated_body", dup}, {"broken_seam", seam}};
        QJsonArray defects;
        const auto severity = (a ? ab_severity_a_ : ab_severity_b_)->currentText();
        for (auto it = flags.begin(); it != flags.end(); ++it) {
            if (it.value().toBool())
                defects.append(QJsonObject{{"flag", it.key()}, {"severity", severity},
                                           {"output_sha256", digest}, {"display_side", side}});
        }
        const QJsonObject observation{
            {"defects", defects}, {"view_mode", ab_view_combo_->currentText()},
            {"schema", "rp-stitch-ratings@2"}, {"pair_id", pair_id}, {"ts", timestamp},
            {"session_id", ab_identity_["session_id"]}, {"case_id", ab_identity_["case_id"]},
            {"revision", ab_revision_edit_->text().trimmed()}, {"rater", ab_reviewer_edit_->text().trimmed()},
            {"output_sha256", digest}, {"method", method}, {"side", candidate ? "candidate" : "baseline"},
            {"display_side", side}, {"preference", preference}, {"score", a ? score_a : score_b},
            {"vetoes", vetoes}, {"structural_flags", flags}, {"note", note}
        };
        payload += QJsonDocument(observation).toJson(QJsonDocument::Compact) + '\n';
    }
    QFile ledger(blind_ratings_path());
    QLockFile lock(ledger.fileName() + ".lock");
    auto save = [&]() {
        QByteArray previous;
        if (ledger.exists()) {
            if (!ledger.open(QIODevice::ReadOnly)) return false;
            previous = ledger.readAll();
            if (ledger.error() != QFileDevice::NoError) return false;
            ledger.close();
            QSaveFile backup(ledger.fileName() + ".bak");
            if (!backup.open(QIODevice::WriteOnly) || backup.write(previous) != previous.size() ||
                !backup.commit()) return false;
            if (!previous.isEmpty() && !previous.endsWith('\n')) previous += '\n';
        }
        QSaveFile next(ledger.fileName());
        return next.open(QIODevice::WriteOnly) && next.write(previous) == previous.size() &&
               next.write(payload) == payload.size() && next.commit();
    };
    if (!QDir().mkpath(QFileInfo(ledger).absolutePath()) || !lock.tryLock(0) ||
        !save()) {
        ab_result_label_->setText("Could not save this rating. Check the review log and retry.");
        return;
    }
    ab_reveal_btn_->setEnabled(true);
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
    set_status("Blind rating saved to " + blind_ratings_path());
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
    if (!blind_ab_.rating || blind_ab_.revealed) return;
    blind_ab_.revealed = true;
    ab_record_btn_->setEnabled(false);
    ab_reveal_btn_->setEnabled(false);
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

QString StitchWorkspaceWidget::current_blind_pack_id() const {
    const QString sid = ab_identity_.value(QStringLiteral("session_id")).toString().trimmed();
    if (!sid.isEmpty() && sid != QStringLiteral("manual")) return sid;
    const QString pid = ab_identity_.value(QStringLiteral("pack_id")).toString().trimmed();
    if (!pid.isEmpty()) return pid;
    const QString ax = ab_x_edit_ ? ab_x_edit_->text().trimmed() : QString();
    if (!ax.isEmpty()) {
        const QDir dir = QFileInfo(ax).dir();
        if (dir.dirName() == QStringLiteral("pairs")) {
            QDir parent = dir;
            if (parent.cdUp()) return parent.dirName();
        }
    }
    return {};
}

QString StitchWorkspaceWidget::current_blind_inspect_uri() const {
    // Preserve frozen blind A/B side order when active (#599).
    const std::string ax = blind_ab_.active ? blind_ab_.option_a_path()
                                            : ab_x_edit_->text().trimmed().toStdString();
    const std::string ay = blind_ab_.active ? blind_ab_.option_b_path()
                                            : ab_y_edit_->text().trimmed().toStdString();
    return QString::fromStdString(inspect_local_ab_target(ax, ay));
}

void StitchWorkspaceWidget::on_ab_open_inspect_clicked() {
    const QString uri = current_blind_inspect_uri();
    if (!uri.isEmpty()) emit inspect_ab_requested(uri);
}

}  // namespace rp::dashboard::stitch
