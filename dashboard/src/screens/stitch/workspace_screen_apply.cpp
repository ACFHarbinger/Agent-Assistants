#include "workspace_screen.hpp"
#include "repair_compare.hpp"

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

void StitchWorkspaceWidget::apply_workspace_json(const std::string& json_text) {
    JsonValue parsed;
    if (!rp::dashboard::json_util::json_parse(json_text, parsed)) return;
    ++edit_generation_;
    data_ = WorkspaceData::from_json(parsed);
    edits_.clear();
    disabled_edges_.clear();
    if (const auto* adj = parsed.find("adjustments")) {
        if (const auto* pairs = adj->find("disabled_edges"); pairs && pairs->is_array()) {
            for (const auto& pair : *pairs->as_array()) {
                const auto* indices = pair.as_array();
                if (indices && indices->size() == 2) {
                    const int a = static_cast<int>(indices->at(0).as_int(-1));
                    const int b = static_cast<int>(indices->at(1).as_int(-1));
                    if (a >= 0 && b >= 0) disabled_edges_.insert(edge_key(a, b));
                }
            }
        }
    }
    compare_pixels_btn_->setEnabled(false);
    saved_.reset();
    unapplied_edges_label_->hide();
    rerun_.reset();
    path_edit_->setText(QString::fromStdString(data_.output_path));
    ab_x_edit_->setText(QString::fromStdString(data_.output_path));

    if (data_.summary.present) {
        QString text = QString("%1/%2 valid edges · %3 inliers · %4 outliers · mean residual %5 px · mode=%6 · anchor=#%7")
                           .arg(data_.summary.valid_edges)
                           .arg(data_.summary.total_edges)
                           .arg(data_.summary.inlier_edges)
                           .arg(data_.summary.outlier_edges)
                           .arg(data_.summary.mean_residual_px, 0, 'f', 3)
                           .arg(QString::fromStdString(data_.pan_mode.empty() ? "asp" : data_.pan_mode),
                                QString::number(data_.anchor));
        if (!data_.summary.blending_mode.empty()) {
            text += QString(" · blend=%1").arg(QString::fromStdString(data_.summary.blending_mode));
        }
        if (data_.summary.animation_cluster_count > 0) {
            text += QString(" · masked clusters=%1 (%2%)")
                        .arg(data_.summary.animation_cluster_count)
                        .arg(data_.summary.animation_cluster_pct, 0, 'f', 1);
        }
        summary_label_->setText(text);
    } else {
        summary_label_->setText(QString("Loaded %1 (%2 frames)")
                                    .arg(QString::fromStdString(data_.output_path), QString::number(data_.frames.size())));
    }

    if (data_.adjustment_versions.empty()) {
        versions_label_->setText("Adjustment versions: original only");
    } else {
        QStringList vs;
        for (const auto& v : data_.adjustment_versions) vs << QString::fromStdString(v);
        versions_label_->setText("Adjustment versions: " + vs.join(", "));
    }

    rebuild_graph();
    rebuild_edge_table();
    rebuild_table();
    update_validation_ui();
    update_adjustment_previews();
    rebuild_hitl_combos();
    analyze_animation_clusters();
    load_rerun_btn_->setEnabled(false);
    ab_btn_->setEnabled(false);
    const auto loaded_poses = repair::poses(data_.poses_path);
    compare_pixels_btn_->setEnabled(repair::has_origin(loaded_poses) && !data_.output_path.empty()
                                    && !data_.frames.empty());
}

void StitchWorkspaceWidget::apply_saved_adjustments_json(const std::string& json_text) {
    JsonValue parsed;
    if (!rp::dashboard::json_util::json_parse(json_text, parsed)) return;
    const auto generation = ++edit_generation_;
    saved_ = SavedAdjustmentsResult::from_json(parsed);
    const auto* edges = parsed.find("disabled_edges");
    const bool disabled = edges && edges->is_array() ? !edges->as_array()->empty() : !disabled_edges_.empty();
    unapplied_edges_label_->setVisible(disabled && !saved_->edge_disables_applied);
    if (!saved_->adjustments_path.empty()) {
        const std::string vname = QFileInfo(QString::fromStdString(saved_->adjustments_path)).fileName().toStdString();
        if (std::find(data_.adjustment_versions.begin(), data_.adjustment_versions.end(), vname) ==
            data_.adjustment_versions.end()) {
            data_.adjustment_versions.push_back(vname);
        }
        QStringList vs;
        for (const auto& v : data_.adjustment_versions) vs << QString::fromStdString(v);
        versions_label_->setText("Adjustment versions: " + vs.join(", "));
        const JsonValue body = build_rerun_payload(saved_->adjustments_path);
        const std::string body_str = rp::dashboard::json_util::json_stringify(body);
        emit rerun_requested(QString::fromStdString(body_str));
        set_status(QString("Saved adjustments v%1 — re-compositing panorama…").arg(saved_->version));
        post_json_raw("/stitch/rerun", body_str,
                      [this, generation](bool ok, const std::string& resp, const QString& err) {
                          if (generation != edit_generation_) return;
                          if (!ok) {
                              set_status("Re-run failed: " + err);
                              return;
                          }
                          apply_rerun_json(resp);
                          set_status("Re-run complete.");
                      });
    }
}

void StitchWorkspaceWidget::apply_rerun_json(const std::string& json_text) {
    JsonValue parsed;
    if (!rp::dashboard::json_util::json_parse(json_text, parsed)) return;
    rerun_ = RerunResult::from_json(parsed);
    result_label_->setText(
        QString("Re-run complete: %1 (%2×%3, %4/%5 frames enabled)")
            .arg(QString::fromStdString(rerun_->output_path), QString::number(rerun_->width),
                 QString::number(rerun_->height), QString::number(rerun_->enabled_frames),
                 QString::number(rerun_->total_frames)));
    const std::string ab = inspect_local_ab_target(data_.output_path, rerun_->output_path);
    ab_btn_->setEnabled(!ab.empty());
    const auto metadata = repair::poses(rerun_->poses_path);
    compare_pixels_btn_->setEnabled((!ab.empty() && metadata.contains("panorama_origin")
                                     && !data_.poses_path.empty())
                                    || (repair::has_origin(repair::poses(data_.poses_path))
                                        && !data_.frames.empty()));
    // The rerun writes a NEW adjustments path. Compare the source field in its pose
    // sidecar to the saved version, so an older solve cannot clear a later warning.
    const bool matches_save = !saved_ || saved_->adjustments_path.empty() ||
        metadata["source_adjustments_path"].toString().toStdString() == saved_->adjustments_path;
    if (matches_save && metadata["method"].toString() == "stitcher_v0_resolved") {
        unapplied_edges_label_->hide();
        const auto edges = repair::poses(rerun_->adjustments_path)["disabled_edges"];
        auto msg = result_label_->text() + " · graph re-solved";
        if (edges.isArray()) msg += QString(" · %1 disabled edges").arg(edges.toArray().size());
        result_label_->setText(msg);
    }
    load_rerun_btn_->setEnabled(!rerun_->output_path.empty());
    ab_y_edit_->setText(QString::fromStdString(rerun_->output_path));
    update_adjustment_previews();
}

EditValidationResult StitchWorkspaceWidget::current_validation() const {
    return validate_frame_edits(data_.frames, edits_);
}

void StitchWorkspaceWidget::set_frame_delta(int frame_index, double dtx, double dty, double dscale,
                                            std::optional<bool> enabled,
                                            std::optional<std::string> note) {
    auto& ed = edits_[frame_index];
    ed.dtx = QString::number(dtx, 'f', 2).toStdString();
    ed.dty = QString::number(dty, 'f', 2).toStdString();
    ed.dscale = QString::number(dscale, 'f', 4).toStdString();
    if (enabled.has_value()) ed.enabled = *enabled;
    if (note.has_value()) ed.note = *note;
    rebuild_graph();
    rebuild_table();
    update_validation_ui();
    refresh_hitl_canvas();
}

void StitchWorkspaceWidget::save_and_rerun() {
    on_save_and_rerun();
}

void StitchWorkspaceWidget::on_browse_output() {
    const QString chosen = QFileDialog::getOpenFileName(
        this, "Select Stitched Panorama or Sidecar", path_edit_->text(),
        "Stitch Outputs (*.png *.json);;All Files (*)");
    if (!chosen.isEmpty()) {
        load_workspace(chosen);
    }
}

void StitchWorkspaceWidget::on_load_clicked() {
    const QString target = path_edit_->text().trimmed();
    if (!target.isEmpty()) load_workspace(target);
}

void StitchWorkspaceWidget::on_edge_toggled(const QString& key) {
    const std::string k = key.toStdString();
    if (disabled_edges_.count(k)) disabled_edges_.erase(k);
    else disabled_edges_.insert(k);
    rebuild_graph();
    rebuild_edge_table();
    update_validation_ui();
}

void StitchWorkspaceWidget::on_edge_table_changed(int row, int column) {
    if (syncing_edges_ || column != 7 || row < 0 || static_cast<size_t>(row) >= data_.edges.size()) return;
    auto* item = edges_table_->item(row, column);
    if (!item) return;
    const auto& e = data_.edges[static_cast<size_t>(row)];
    const std::string k = edge_key(e.src_index, e.dst_index);
    if (item->checkState() == Qt::Checked) disabled_edges_.erase(k);
    else disabled_edges_.insert(k);
    rebuild_graph();
}

void StitchWorkspaceWidget::on_table_cell_changed(int row, int column) {
    if (syncing_table_ || row < 0 || static_cast<size_t>(row) >= data_.frames.size()) return;
    const int idx = data_.frames[static_cast<size_t>(row)].index;
    auto* item = frames_table_->item(row, column);
    if (!item) return;

    if (column == 2) {
        edits_[idx].enabled = (item->checkState() == Qt::Checked);
        rebuild_graph();
    } else if (column == 4) {
        edits_[idx].dtx = item->text().toStdString();
    } else if (column == 5) {
        edits_[idx].dty = item->text().toStdString();
    } else if (column == 6) {
        edits_[idx].dscale = item->text().toStdString();
    } else if (column == 7) {
        edits_[idx].note = item->text().toStdString();
    }
    update_validation_ui();
    refresh_hitl_canvas();
}

void StitchWorkspaceWidget::on_reset_all() {
    edits_.clear();
    disabled_edges_.clear();
    rebuild_graph();
    rebuild_edge_table();
    rebuild_table();
    update_validation_ui();
    refresh_hitl_canvas();
}

void StitchWorkspaceWidget::on_save_and_rerun() {
    if (data_.output_path.empty() || !current_validation().ok()) return;
    const auto generation = ++edit_generation_;
    const JsonValue body = build_adjustments_payload(data_, edits_, disabled_edges_);
    const std::string body_str = rp::dashboard::json_util::json_stringify(body);
    emit save_adjustments_requested(QString::fromStdString(body_str));
    set_status("Saving adjustments sidecar…");
    post_json_raw("/stitch/adjustments", body_str,
                  [this, generation](bool ok, const std::string& resp, const QString& err) {
                      if (generation != edit_generation_) return;
                      if (!ok) {
                          set_status("Save adjustments failed: " + err);
                          return;
                      }
                      apply_saved_adjustments_json(resp);
                  });
}

void StitchWorkspaceWidget::on_load_rerun_output() {
    if (rerun_.has_value() && !rerun_->output_path.empty()) {
        load_workspace(QString::fromStdString(rerun_->output_path));
    }
}

void StitchWorkspaceWidget::on_open_ab() {
    if (!rerun_.has_value()) return;
    const std::string ab = inspect_local_ab_target(data_.output_path, rerun_->output_path);
    if (!ab.empty()) emit inspect_ab_requested(QString::fromStdString(ab));
}

void StitchWorkspaceWidget::rebuild_graph() {
    graph_widget_->set_layout_data(compute_match_graph_layout(data_, edits_, disabled_edges_));
}

void StitchWorkspaceWidget::rebuild_edge_table() {
    syncing_edges_ = true;
    edges_table_->setRowCount(static_cast<int>(data_.edges.size()));
    for (size_t i = 0; i < data_.edges.size(); ++i) {
        const auto& e = data_.edges[i];
        const int r = static_cast<int>(i);
        const std::string k = edge_key(e.src_index, e.dst_index);
        const bool is_disabled = disabled_edges_.count(k) > 0;

        auto make_ro = [](const QString& txt) {
            auto* it = new QTableWidgetItem(txt);
            it->setFlags(it->flags() & ~Qt::ItemIsEditable);
            return it;
        };
        edges_table_->setItem(r, 0, make_ro(QString("#%1 → #%2").arg(e.src_index).arg(e.dst_index)));
        edges_table_->setItem(r, 1, make_ro(QString::number(e.span)));
        edges_table_->setItem(r, 2, make_ro(QString::fromStdString(e.source.empty() ? "adjacent" : e.source)));
        edges_table_->setItem(r, 3, make_ro(e.ncc_peak.has_value() ? QString::number(*e.ncc_peak, 'f', 3) : "—"));
        edges_table_->setItem(r, 4, make_ro(e.psr.has_value() ? QString::number(*e.psr, 'f', 2) : "—"));
        edges_table_->setItem(r, 5, make_ro(e.residual_px.has_value() ? QString::number(*e.residual_px, 'f', 3) : "—"));
        const QString verdict = !e.valid ? "rejected" : (!e.inlier ? "outlier" : "inlier");
        edges_table_->setItem(r, 6, make_ro(verdict));

        auto* en_it = new QTableWidgetItem();
        en_it->setFlags((en_it->flags() & ~Qt::ItemIsEditable) | Qt::ItemIsUserCheckable);
        en_it->setCheckState(is_disabled ? Qt::Unchecked : Qt::Checked);
        edges_table_->setItem(r, 7, en_it);
    }
    syncing_edges_ = false;
}

void StitchWorkspaceWidget::rebuild_table() {
    syncing_table_ = true;
    frames_table_->setRowCount(static_cast<int>(data_.frames.size()));
    for (size_t i = 0; i < data_.frames.size(); ++i) {
        const auto& f = data_.frames[i];
        auto ed_it = edits_.find(f.index);
        const FrameEdit* ed = (ed_it == edits_.end()) ? nullptr : &ed_it->second;
        const int r = static_cast<int>(i);

        auto* idx_item = new QTableWidgetItem(QString::number(f.index));
        idx_item->setFlags(idx_item->flags() & ~Qt::ItemIsEditable);
        frames_table_->setItem(r, 0, idx_item);

        auto* name_item = new QTableWidgetItem(QFileInfo(QString::fromStdString(f.path)).fileName());
        name_item->setToolTip(QString::fromStdString(f.path));
        name_item->setFlags(name_item->flags() & ~Qt::ItemIsEditable);
        frames_table_->setItem(r, 1, name_item);

        auto* en_item = new QTableWidgetItem();
        en_item->setFlags((en_item->flags() & ~Qt::ItemIsEditable) | Qt::ItemIsUserCheckable);
        en_item->setCheckState(effective_enabled(f, ed) ? Qt::Checked : Qt::Unchecked);
        frames_table_->setItem(r, 2, en_item);

        auto* base_item = new QTableWidgetItem(
            QString("(%1, %2, %3)")
                .arg(f.base_tx, 0, 'f', 1)
                .arg(f.base_ty, 0, 'f', 1)
                .arg(f.base_scale, 0, 'f', 3));
        base_item->setFlags(base_item->flags() & ~Qt::ItemIsEditable);
        frames_table_->setItem(r, 3, base_item);

        frames_table_->setItem(r, 4, new QTableWidgetItem(QString::number(effective_dtx(f, ed), 'f', 2)));
        frames_table_->setItem(r, 5, new QTableWidgetItem(QString::number(effective_dty(f, ed), 'f', 2)));
        frames_table_->setItem(r, 6, new QTableWidgetItem(QString::number(effective_dscale(f, ed), 'f', 4)));
        frames_table_->setItem(r, 7, new QTableWidgetItem(QString::fromStdString(effective_note(f, ed))));
    }
    syncing_table_ = false;
}

void StitchWorkspaceWidget::update_validation_ui() {
    const auto val = current_validation();
    if (val.ok()) {
        validation_label_->hide();
    } else {
        QStringList lines;
        for (const auto& e : val.errors) lines << QString::fromStdString(e);
        validation_label_->setText(lines.join("\n"));
        validation_label_->show();
    }
    rerun_btn_->setEnabled(!data_.output_path.empty() && !data_.frames.empty() && val.ok());
}

void StitchWorkspaceWidget::update_adjustment_previews() {
    if (!data_.output_path.empty()) {
        QPixmap orig(QString::fromStdString(data_.output_path));
        if (!orig.isNull()) {
            orig_preview_label_->setPixmap(orig.scaled(420, 180, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            orig_preview_label_->setToolTip(QString::fromStdString(data_.output_path));
        }
    }
    if (rerun_.has_value() && !rerun_->output_path.empty()) {
        QPixmap rr(QString::fromStdString(rerun_->output_path));
        if (!rr.isNull()) {
            rerun_preview_label_->setPixmap(rr.scaled(420, 180, Qt::KeepAspectRatio, Qt::SmoothTransformation));
            rerun_preview_label_->setToolTip(QString::fromStdString(rerun_->output_path));
        }
    } else {
        rerun_preview_label_->setPixmap(QPixmap());
        rerun_preview_label_->setText("Re-run panorama (not yet run)");
    }
}

// ============================================================================
// Hybrid HITL Implementation
// ============================================================================

void StitchWorkspaceWidget::rebuild_hitl_combos() {
    hitl_ref_combo_->blockSignals(true);
    hitl_tgt_combo_->blockSignals(true);
    hitl_ref_combo_->clear();
    hitl_tgt_combo_->clear();
    for (const auto& f : data_.frames) {
        const QString lbl = QString("#%1 · %2").arg(f.index).arg(QFileInfo(QString::fromStdString(f.path)).fileName());
        hitl_ref_combo_->addItem(lbl, f.index);
        hitl_tgt_combo_->addItem(lbl, f.index);
    }
    if (data_.frames.size() >= 2) {
        hitl_ref_combo_->setCurrentIndex(0);
        hitl_tgt_combo_->setCurrentIndex(1);
    }
    hitl_ref_combo_->blockSignals(false);
    hitl_tgt_combo_->blockSignals(false);
    refresh_hitl_canvas();
}

void StitchWorkspaceWidget::on_hitl_selection_changed() {
    refresh_hitl_canvas();
}

void StitchWorkspaceWidget::on_hitl_jump_worst() {
    const auto worst = find_worst_edge(data_);
    if (!worst.has_value()) {
        set_status("No edges available in match graph.");
        return;
    }
    const int ref_pos = hitl_ref_combo_->findData(worst->src_index);
    const int tgt_pos = hitl_tgt_combo_->findData(worst->dst_index);
    if (ref_pos >= 0) hitl_ref_combo_->setCurrentIndex(ref_pos);
    if (tgt_pos >= 0) hitl_tgt_combo_->setCurrentIndex(tgt_pos);
    set_status(QString("Focused worst edge #%1 → #%2 (residual %3 px).")
                   .arg(worst->src_index)
                   .arg(worst->dst_index)
                   .arg(worst->residual_px.value_or(0.0), 0, 'f', 3));
}

void StitchWorkspaceWidget::on_hitl_nudge(double dx, double dy, double dscale) {
    if (data_.frames.empty() || hitl_tgt_combo_->currentIndex() < 0) return;
    const int tgt_idx = hitl_tgt_combo_->currentData().toInt();
    for (const auto& f : data_.frames) {
        if (f.index != tgt_idx) continue;
        auto it = edits_.find(f.index);
        const FrameEdit* ed = (it == edits_.end()) ? nullptr : &it->second;
        const double nx = effective_dtx(f, ed) + dx;
        const double ny = effective_dty(f, ed) + dy;
        const double ns = effective_dscale(f, ed) + dscale;
        set_frame_delta(tgt_idx, nx, ny, ns);
        return;
    }
}

void StitchWorkspaceWidget::on_hitl_toggle_enabled() {
    if (data_.frames.empty() || hitl_tgt_combo_->currentIndex() < 0) return;
    const int tgt_idx = hitl_tgt_combo_->currentData().toInt();
    for (const auto& f : data_.frames) {
        if (f.index != tgt_idx) continue;
        auto it = edits_.find(f.index);
        const FrameEdit* ed = (it == edits_.end()) ? nullptr : &it->second;
        edits_[tgt_idx].enabled = !effective_enabled(f, ed);
        rebuild_graph();
        rebuild_table();
        update_validation_ui();
        refresh_hitl_canvas();
        return;
    }
}

void StitchWorkspaceWidget::on_compare_pixels() {
    std::vector<repair::SourceFrame> sources;
    for (const auto& f : data_.frames) {
        const auto it = edits_.find(f.index);
        const FrameEdit* ed = it == edits_.end() ? nullptr : &it->second;
        if (!effective_enabled(f, ed) || f.path.empty()) continue;
        sources.push_back({QString::fromStdString(f.path), QString("#%1").arg(f.index),
                           {f.base_tx + effective_dtx(f, ed), f.base_ty + effective_dty(f, ed),
                            f.base_scale + effective_dscale(f, ed)}});
    }
    const std::string repair_path = rerun_ ? rerun_->output_path : std::string();
    const std::string repair_poses = rerun_ ? rerun_->poses_path : std::string();
    repair::compare(this, data_.output_path, repair_path, data_.poses_path, repair_poses, sources);
}

}  // namespace rp::dashboard::stitch
