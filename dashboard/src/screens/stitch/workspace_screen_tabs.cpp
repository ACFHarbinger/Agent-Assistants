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

void StitchWorkspaceWidget::build_adjustments_tab() {
    auto* page = new QWidget(tabs_);
    auto* layout = new QVBoxLayout(page);

    auto* splitter = new QSplitter(Qt::Vertical, page);

    auto* top_box = new QGroupBox("Per-Frame Pose Adjustments (dtx / dty / dscale / enabled / note)", splitter);
    auto* top_layout = new QVBoxLayout(top_box);
    frames_table_ = new QTableWidget(0, 8, top_box);
    frames_table_->setHorizontalHeaderLabels(
        {"#", "Frame", "Enabled", "Base (tx, ty, s)", "dtx (px)", "dty (px)", "dscale", "Note"});
    frames_table_->verticalHeader()->setVisible(false);
    frames_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    frames_table_->horizontalHeader()->setStretchLastSection(true);
    top_layout->addWidget(frames_table_, 1);

    versions_label_ = new QLabel("Adjustment versions: none", top_box);
    versions_label_->setWordWrap(true);
    top_layout->addWidget(versions_label_);
    unapplied_edges_label_ = new QLabel("Edge disables were saved but did not affect this panorama.", top_box);
    unapplied_edges_label_->setObjectName("stitchUnappliedEdges");
    unapplied_edges_label_->setWordWrap(true);
    unapplied_edges_label_->hide();
    top_layout->addWidget(unapplied_edges_label_);

    validation_label_ = new QLabel(top_box);
    validation_label_->setStyleSheet("color: #f87171;");
    validation_label_->setWordWrap(true);
    validation_label_->hide();
    top_layout->addWidget(validation_label_);

    auto* act_row = new QHBoxLayout();
    auto* reset_btn = new QPushButton("Reset Edits", top_box);
    rerun_btn_ = new QPushButton("Save Adjustments && Re-run", top_box);
    rerun_btn_->setEnabled(false);
    load_rerun_btn_ = new QPushButton("Load Re-run Output", top_box);
    load_rerun_btn_->setEnabled(false);
    ab_btn_ = new QPushButton("Inspect A/B", top_box);
    ab_btn_->setEnabled(false);
    act_row->addWidget(reset_btn);
    act_row->addWidget(rerun_btn_);
    act_row->addWidget(load_rerun_btn_);
    act_row->addWidget(ab_btn_);
    compare_pixels_btn_ = new QPushButton("Compare pixels", top_box);
    compare_pixels_btn_->setObjectName("stitchComparePixels");
    compare_pixels_btn_->setEnabled(false);
    act_row->addWidget(compare_pixels_btn_);
    connect(compare_pixels_btn_, &QPushButton::clicked, this, [this] {
        if (rerun_) repair::compare(this, data_.output_path, rerun_->output_path,
                                    data_.poses_path, rerun_->poses_path);
    });
    top_layout->addLayout(act_row);

    result_label_ = new QLabel(top_box);
    result_label_->setWordWrap(true);
    top_layout->addWidget(result_label_);
    splitter->addWidget(top_box);

    auto* prev_box = new QGroupBox("Before / After Panorama Preview", splitter);
    auto* prev_row = new QHBoxLayout(prev_box);
    orig_preview_label_ = new QLabel("Original panorama", prev_box);
    orig_preview_label_->setAlignment(Qt::AlignCenter);
    orig_preview_label_->setMinimumHeight(140);
    orig_preview_label_->setStyleSheet("border: 1px solid rgba(255,255,255,0.12); background: rgba(0,0,0,0.2);");
    rerun_preview_label_ = new QLabel("Re-run panorama (not yet run)", prev_box);
    rerun_preview_label_->setAlignment(Qt::AlignCenter);
    rerun_preview_label_->setMinimumHeight(140);
    rerun_preview_label_->setStyleSheet("border: 1px solid rgba(255,255,255,0.12); background: rgba(0,0,0,0.2);");
    prev_row->addWidget(orig_preview_label_, 1);
    prev_row->addWidget(rerun_preview_label_, 1);
    splitter->addWidget(prev_box);

    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 2);
    layout->addWidget(splitter, 1);

    connect(frames_table_, &QTableWidget::cellChanged, this, &StitchWorkspaceWidget::on_table_cell_changed);
    connect(reset_btn, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_reset_all);
    connect(rerun_btn_, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_save_and_rerun);
    connect(load_rerun_btn_, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_load_rerun_output);
    connect(ab_btn_, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_open_ab);

    tabs_->addTab(page, "2. Adjustments");
}

void StitchWorkspaceWidget::build_hitl_tab() {
    auto* page = new QWidget(tabs_);
    auto* layout = new QVBoxLayout(page);

    auto* top_row = new QHBoxLayout();
    hitl_ref_combo_ = new QComboBox(page);
    hitl_tgt_combo_ = new QComboBox(page);
    hitl_blend_combo_ = new QComboBox(page);
    hitl_blend_combo_->addItem("Onion-Skin (50%)", 0);
    hitl_blend_combo_->addItem("Difference", 1);
    hitl_blend_combo_->addItem("Checkerboard", 2);
    auto* worst_btn = new QPushButton("Jump to Worst Edge", page);

    top_row->addWidget(new QLabel("Reference:", page));
    top_row->addWidget(hitl_ref_combo_, 1);
    top_row->addWidget(new QLabel("Target (editable):", page));
    top_row->addWidget(hitl_tgt_combo_, 1);
    top_row->addWidget(new QLabel("Overlay:", page));
    top_row->addWidget(hitl_blend_combo_);
    top_row->addWidget(worst_btn);
    layout->addLayout(top_row);

    hitl_canvas_ = new HitlOverlayWidget(page);
    layout->addWidget(hitl_canvas_, 1);

    hitl_pose_label_ = new QLabel("Select a reference and target frame to inspect or drag-nudge pose.", page);
    hitl_pose_label_->setWordWrap(true);
    layout->addWidget(hitl_pose_label_);

    auto* nudge_row1 = new QHBoxLayout();
    auto* left5 = new QPushButton("← 5px", page);
    auto* left1 = new QPushButton("← 1px", page);
    auto* right1 = new QPushButton("1px →", page);
    auto* right5 = new QPushButton("5px →", page);
    auto* up5 = new QPushButton("↑ 5px", page);
    auto* up1 = new QPushButton("↑ 1px", page);
    auto* down1 = new QPushButton("1px ↓", page);
    auto* down5 = new QPushButton("5px ↓", page);
    for (auto* b : {left5, left1, right1, right5, up5, up1, down1, down5}) {
        b->setMaximumWidth(96);
        nudge_row1->addWidget(b);
    }
    nudge_row1->addStretch(1);
    layout->addLayout(nudge_row1);

    auto* nudge_row2 = new QHBoxLayout();
    auto* sc_down = new QPushButton("Scale -0.01", page);
    auto* sc_up = new QPushButton("Scale +0.01", page);
    auto* tog_en = new QPushButton("Toggle Enabled", page);
    nudge_row2->addWidget(sc_down);
    nudge_row2->addWidget(sc_up);
    nudge_row2->addWidget(tog_en);
    nudge_row2->addStretch(1);
    layout->addLayout(nudge_row2);

    auto* note_row = new QHBoxLayout();
    hitl_note_edit_ = new QLineEdit(page);
    hitl_note_edit_->setPlaceholderText("HITL alignment note for target frame…");
    auto* save_hitl_btn = new QPushButton("Apply Note && Re-run Stitch", page);
    note_row->addWidget(hitl_note_edit_, 1);
    note_row->addWidget(save_hitl_btn);
    layout->addLayout(note_row);

    connect(hitl_ref_combo_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &StitchWorkspaceWidget::on_hitl_selection_changed);
    connect(hitl_tgt_combo_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &StitchWorkspaceWidget::on_hitl_selection_changed);
    connect(hitl_blend_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx == 1) hitl_canvas_->set_blend_mode(HitlOverlayWidget::BlendMode::Difference);
        else if (idx == 2) hitl_canvas_->set_blend_mode(HitlOverlayWidget::BlendMode::Checkerboard);
        else hitl_canvas_->set_blend_mode(HitlOverlayWidget::BlendMode::OnionSkin);
    });
    connect(worst_btn, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_hitl_jump_worst);
    connect(hitl_canvas_, &HitlOverlayWidget::nudged_delta, this,
            [this](double dx, double dy) { on_hitl_nudge(dx, dy, 0.0); });

    connect(left5, &QPushButton::clicked, this, [this]() { on_hitl_nudge(-5.0, 0.0, 0.0); });
    connect(left1, &QPushButton::clicked, this, [this]() { on_hitl_nudge(-1.0, 0.0, 0.0); });
    connect(right1, &QPushButton::clicked, this, [this]() { on_hitl_nudge(1.0, 0.0, 0.0); });
    connect(right5, &QPushButton::clicked, this, [this]() { on_hitl_nudge(5.0, 0.0, 0.0); });
    connect(up5, &QPushButton::clicked, this, [this]() { on_hitl_nudge(0.0, -5.0, 0.0); });
    connect(up1, &QPushButton::clicked, this, [this]() { on_hitl_nudge(0.0, -1.0, 0.0); });
    connect(down1, &QPushButton::clicked, this, [this]() { on_hitl_nudge(0.0, 1.0, 0.0); });
    connect(down5, &QPushButton::clicked, this, [this]() { on_hitl_nudge(0.0, 5.0, 0.0); });
    connect(sc_down, &QPushButton::clicked, this, [this]() { on_hitl_nudge(0.0, 0.0, -0.01); });
    connect(sc_up, &QPushButton::clicked, this, [this]() { on_hitl_nudge(0.0, 0.0, 0.01); });
    connect(tog_en, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_hitl_toggle_enabled);
    connect(save_hitl_btn, &QPushButton::clicked, this, [this]() {
        const int tgt_idx = hitl_tgt_combo_->currentData().toInt();
        if (!hitl_note_edit_->text().trimmed().isEmpty()) {
            edits_[tgt_idx].note = hitl_note_edit_->text().trimmed().toStdString();
            rebuild_table();
        }
        on_save_and_rerun();
    });

    tabs_->addTab(page, "3. Hybrid HITL");
}

void StitchWorkspaceWidget::build_clusters_tab() {
    auto* page = new QWidget(tabs_);
    auto* layout = new QVBoxLayout(page);

    auto* ctrl = new QHBoxLayout();
    cluster_thresh_spin_ = new QSpinBox(page);
    cluster_thresh_spin_->setRange(4, 128);
    cluster_thresh_spin_->setValue(24);
    auto* run_btn = new QPushButton("Analyze Animation Clusters", page);
    auto* dis_btn = new QPushButton("Disable Frame B in Adjustments", page);
    auto* note_btn = new QPushButton("Annotate Motion Frame", page);
    ctrl->addWidget(new QLabel("Motion L1 threshold:", page));
    ctrl->addWidget(cluster_thresh_spin_);
    ctrl->addWidget(run_btn);
    ctrl->addWidget(dis_btn);
    ctrl->addWidget(note_btn);
    ctrl->addStretch(1);
    layout->addLayout(ctrl);

    cluster_summary_label_ = new QLabel(
        "Detects foreground animation / moving-character clusters across overlapping aligned frames.",
        page);
    cluster_summary_label_->setWordWrap(true);
    layout->addWidget(cluster_summary_label_);

    auto* split = new QSplitter(Qt::Horizontal, page);
    cluster_table_ = new QTableWidget(0, 6, split);
    cluster_table_->setHorizontalHeaderLabels(
        {"Pair", "Overlap (px)", "Moving %", "Clusters", "Severity", "Largest Cluster"});
    cluster_table_->verticalHeader()->setVisible(false);
    cluster_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    cluster_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    cluster_table_->horizontalHeader()->setStretchLastSection(true);
    split->addWidget(cluster_table_);

    cluster_preview_ = new ClusterPreviewWidget(split);
    split->addWidget(cluster_preview_);
    split->setStretchFactor(0, 4);
    split->setStretchFactor(1, 5);
    layout->addWidget(split, 1);

    connect(run_btn, &QPushButton::clicked, this, &StitchWorkspaceWidget::analyze_animation_clusters);
    connect(cluster_table_, &QTableWidget::currentCellChanged,
            this, [this](int, int, int, int) { on_cluster_pair_selected(); });
    connect(dis_btn, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_cluster_disable_frame);
    connect(note_btn, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_cluster_annotate_frame);

    tabs_->addTab(page, "4. Animation Clusters");
}

void StitchWorkspaceWidget::build_blind_ab_tab() {
    auto* page = new QWidget(tabs_);
    auto* layout = new QVBoxLayout(page);

    auto* cand_box = new QGroupBox("Blind A/B Candidates (ASP vs OpenCV or Original vs Re-run)", page);
    auto* cand_v = new QVBoxLayout(cand_box);

    auto* row_x = new QHBoxLayout();
    ab_x_edit_ = new QLineEdit(cand_box);
    ab_x_edit_->setPlaceholderText("Candidate X (e.g. ASP panorama PNG)");
    auto* br_x = new QPushButton("Browse X…", cand_box);
    row_x->addWidget(new QLabel("Candidate X:", cand_box));
    row_x->addWidget(ab_x_edit_, 1);
    row_x->addWidget(br_x);
    cand_v->addLayout(row_x);

    auto* row_y = new QHBoxLayout();
    ab_y_edit_ = new QLineEdit(cand_box);
    ab_y_edit_->setPlaceholderText("Candidate Y (e.g. Re-run or OpenCV panorama PNG)");
    auto* br_y = new QPushButton("Browse Y…", cand_box);
    auto* sib_btn = new QPushButton("Find Sibling", cand_box);
    row_y->addWidget(new QLabel("Candidate Y:", cand_box));
    row_y->addWidget(ab_y_edit_, 1);
    row_y->addWidget(br_y);
    row_y->addWidget(sib_btn);
    cand_v->addLayout(row_y);

    auto* start_row = new QHBoxLayout();
    auto* start_btn = new QPushButton("Start Randomized Blind A/B", cand_box);
    ab_view_combo_ = new QComboBox(cand_box);
    ab_view_combo_->addItem("Side-by-Side (A | B)", 0);
    ab_view_combo_->addItem("Option A Only", 1);
    ab_view_combo_->addItem("Option B Only", 2);
    ab_view_combo_->addItem("Pixel Difference", 3);
    ab_view_combo_->setObjectName("stitchBlindView");
    ab_view_combo_->addItem("Signed Sobel (B − A, display ×2)", 4);
    ab_inspect_btn_ = new QPushButton("Open in Inspect (A/B)", cand_box);
    auto* packs_btn = new QPushButton("Open Blind Packs", cand_box);
    start_row->addWidget(start_btn);
    start_row->addWidget(ab_view_combo_);
    start_row->addWidget(ab_inspect_btn_);
    start_row->addWidget(packs_btn);
    start_row->addStretch(1);
    cand_v->addLayout(start_row);
    layout->addWidget(cand_box);

    // Visual A / B panels
    auto* vis_row = new QHBoxLayout();
    auto* col_a = new QVBoxLayout();
    ab_title_a_label_ = new QLabel("Option A (hidden)", page);
    ab_img_a_label_ = new QLabel("Start Blind A/B to display Option A", page);
    ab_img_a_label_->setAlignment(Qt::AlignCenter);
    ab_img_a_label_->setMinimumSize(300, 200);
    ab_img_a_label_->setStyleSheet("border: 1px solid rgba(255,255,255,0.12); background: rgba(0,0,0,0.22);");
    col_a->addWidget(ab_title_a_label_);
    col_a->addWidget(ab_img_a_label_, 1);

    auto* col_b = new QVBoxLayout();
    ab_title_b_label_ = new QLabel("Option B (hidden)", page);
    ab_img_b_label_ = new QLabel("Start Blind A/B to display Option B", page);
    ab_img_b_label_->setAlignment(Qt::AlignCenter);
    ab_img_b_label_->setMinimumSize(300, 200);
    ab_img_b_label_->setStyleSheet("border: 1px solid rgba(255,255,255,0.12); background: rgba(0,0,0,0.22);");
    col_b->addWidget(ab_title_b_label_);
    col_b->addWidget(ab_img_b_label_, 1);

    vis_row->addLayout(col_a, 1);
    vis_row->addLayout(col_b, 1);
    layout->addLayout(vis_row, 1);

    // Overseer 0-4 rating & separate veto controls (matches pipeline/src/anim/blind_ab.py)
    auto* rate_box = new QGroupBox("Blind Rating (0–4 quality + separate vetoes before Reveal)", page);
    auto* rate_v = new QVBoxLayout(rate_box);
    auto* identity = new QHBoxLayout();
    ab_reviewer_edit_ = new QLineEdit("overseer", rate_box);
    ab_revision_edit_ = new QLineEdit("unversioned", rate_box);
    identity->addWidget(new QLabel("Reviewer", rate_box));
    identity->addWidget(ab_reviewer_edit_);
    identity->addWidget(new QLabel("Code revision", rate_box));
    identity->addWidget(ab_revision_edit_);
    ab_severity_a_ = new QComboBox(rate_box);
    ab_severity_b_ = new QComboBox(rate_box);
    for (auto* severity : {ab_severity_a_, ab_severity_b_}) {
        severity->addItems({"unspecified", "minor", "major", "critical"});
        identity->addWidget(new QLabel(severity == ab_severity_a_ ? "A defects" : "B defects", rate_box));
        identity->addWidget(severity);
    }
    ab_severity_b_->setObjectName("stitchSeverityB");
    rate_v->addLayout(identity);
    auto* r1 = new QHBoxLayout();
    ab_pref_combo_ = new QComboBox(rate_box);
    ab_pref_combo_->addItem("Choose…", "");
    ab_pref_combo_->addItem("Prefer A", "A");
    ab_pref_combo_->addItem("Tie", "tie");
    ab_pref_combo_->addItem("Prefer B", "B");
    ab_score_a_spin_ = new QSpinBox(rate_box);
    ab_score_a_spin_->setRange(-1, 4);
    ab_score_a_spin_->setSpecialValueText("—");
    ab_score_b_spin_ = new QSpinBox(rate_box);
    ab_score_b_spin_->setRange(-1, 4);
    ab_score_b_spin_->setSpecialValueText("—");
    ab_a_torn_chk_ = new QCheckBox("A: Torn face veto", rate_box);
    ab_a_dup_chk_ = new QCheckBox("A: Duplicated body veto", rate_box);
    ab_b_torn_chk_ = new QCheckBox("B: Torn face veto", rate_box);
    ab_b_dup_chk_ = new QCheckBox("B: Duplicated body veto", rate_box);
    r1->addWidget(new QLabel("Preference:", rate_box));
    r1->addWidget(ab_pref_combo_);
    r1->addWidget(new QLabel("Score A (0-4):", rate_box));
    r1->addWidget(ab_score_a_spin_);
    r1->addWidget(new QLabel("Score B (0-4):", rate_box));
    r1->addWidget(ab_score_b_spin_);
    r1->addStretch(1);
    rate_v->addLayout(r1);

    auto* r1b = new QHBoxLayout();
    r1b->addWidget(ab_a_torn_chk_);
    r1b->addWidget(ab_a_dup_chk_);
    r1b->addWidget(ab_b_torn_chk_);
    r1b->addWidget(ab_b_dup_chk_);
    ab_a_seam_chk_ = new QCheckBox("A: Broken seam", rate_box);
    ab_b_seam_chk_ = new QCheckBox("B: Broken seam", rate_box);
    r1b->addWidget(ab_a_seam_chk_);
    r1b->addWidget(ab_b_seam_chk_);
    r1b->addStretch(1);
    rate_v->addLayout(r1b);

    auto* r2 = new QHBoxLayout();
    ab_note_edit_ = new QLineEdit(rate_box);
    ab_note_edit_->setPlaceholderText("Overseer blind review note…");
    ab_record_btn_ = new QPushButton("Record Blind Rating", rate_box);
    ab_record_btn_->setEnabled(false);
    ab_reveal_btn_ = new QPushButton("Reveal Identities", rate_box);
    ab_reveal_btn_->setEnabled(false);
    r2->addWidget(ab_note_edit_, 1);
    r2->addWidget(ab_record_btn_);
    r2->addWidget(ab_reveal_btn_);
    rate_v->addLayout(r2);

    ab_result_label_ = new QLabel(rate_box);
    ab_result_label_->setWordWrap(true);
    rate_v->addWidget(ab_result_label_);
    layout->addWidget(rate_box);

    connect(br_x, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_ab_browse_x);
    connect(br_y, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_ab_browse_y);
    connect(sib_btn, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_ab_find_sibling);
    connect(start_btn, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_ab_start_clicked);
    connect(ab_view_combo_, qOverload<int>(&QComboBox::currentIndexChanged),
            this, &StitchWorkspaceWidget::on_ab_view_mode_changed);
    connect(ab_record_btn_, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_ab_record_clicked);
    connect(ab_reveal_btn_, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_ab_reveal_clicked);
    connect(ab_inspect_btn_, &QPushButton::clicked, this, &StitchWorkspaceWidget::on_ab_open_inspect_clicked);
    connect(packs_btn, &QPushButton::clicked, this, [this]() {
        emit open_blind_packs_requested(current_blind_pack_id());
    });

    tabs_->addTab(page, "5. Blind A/B");
}

void StitchWorkspaceWidget::set_status(const QString& msg) {
    status_label_->setText(msg);
    emit status_message(msg);
}

void StitchWorkspaceWidget::get_raw(const std::string& path,
                                    std::function<void(bool, const QByteArray&, const QString&)> cb) {
    api_.get_bytes(QString::fromStdString(path), [cb = std::move(cb)](const rp::dashboard::ApiResponse& r) {
        cb(r.ok, r.raw_body, r.error);
    });
}

void StitchWorkspaceWidget::post_json_raw(const std::string& path, const std::string& body,
                                          std::function<void(bool, const std::string&, const QString&)> cb) {
    api_.post(QString::fromStdString(path), QByteArray::fromStdString(body),
              [cb = std::move(cb)](const rp::dashboard::ApiResponse& r) {
                  cb(r.ok, r.raw_body.toStdString(), r.error);
              });
}

void StitchWorkspaceWidget::set_path_draft(const QString& path) {
    path_edit_->setText(path);
}

void StitchWorkspaceWidget::reload_current() {
    const QString trimmed = path_edit_->text().trimmed();
    if (trimmed.isEmpty()) {
        in_flight_ = 0;
        status_strip_->set_empty(QStringLiteral("No workspace loaded"),
                                 QStringLiteral("Open a stitch output from the Stitch screen "
                                                "(Open Workspace) or paste an output path above."));
        return;
    }
    load_workspace(trimmed);
}

void StitchWorkspaceWidget::load_workspace(const QString& output_path) {
    const QString trimmed = output_path.trimmed();
    if (trimmed.isEmpty()) {
        reload_current();
        return;
    }
    path_edit_->setText(trimmed);
    emit load_workspace_requested(trimmed);
    status_strip_->set_loading(QStringLiteral("Loading the stitch workspace…"));
    ++in_flight_;
    const std::string route = "/stitch/workspace?path=" +
                              rp::dashboard::json_util::url_encode(trimmed.toStdString());
    get_raw(route, [this](bool ok, const QByteArray& bytes, const QString& err) {
        if (!ok) {
            in_flight_ = 0;
            status_strip_->set_error(QStringLiteral("Workspace load failed: %1").arg(err));
            set_status("Workspace load failed: " + err);
            return;
        }
        apply_workspace_json(bytes.toStdString());
        if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
        set_status("Loaded ASP stitch workspace.");
    });
}

}  // namespace rp::dashboard::stitch
