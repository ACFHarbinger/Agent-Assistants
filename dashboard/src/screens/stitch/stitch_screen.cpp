#include "stitch_screen.hpp"

#include "workspace_model.hpp"
#include "ui/frame/contact_sheet_keys.hpp"
#include "ui/theme/theme_metrics.hpp"

#include <QKeyEvent>

#include <QApplication>
#include <QCheckBox>
#include <QClipboard>
#include <QComboBox>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QListWidgetItem>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>
#include <set>

namespace rp::dashboard::stitch {


StitchWidget::StitchWidget(QWidget* parent) : QWidget(parent) {
    setFocusPolicy(Qt::StrongFocus);
    auto* root = new QVBoxLayout(this);
    status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
    root->addWidget(status_strip_);
    connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
            [this] { refresh_recent_jobs(); });
    ui::theme_gaps(this, root, "space_sm", {"space_md"});

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    // ======================== LEFT COLUMN: Inputs & Settings ========================
    auto* left_scroll = new QScrollArea(splitter);
    left_scroll->setWidgetResizable(true);
    left_scroll->setFrameShape(QFrame::NoFrame);
    auto* left_panel = new QWidget(left_scroll);
    auto* left_layout = new QVBoxLayout(left_panel);
    ui::theme_gaps(left_panel, left_layout, "space_md", {"0", "0", "space_sm", "0"});

    // --- Inputs list ---
    auto* in_box = new QGroupBox("Stitch Inputs", left_panel);
    auto* in_layout = new QVBoxLayout(in_box);

    auto* add_row = new QHBoxLayout();
    path_draft_edit_ = new QLineEdit(in_box);
    path_draft_edit_->setPlaceholderText("Paste comma-separated image paths or Browse…");
    auto* add_draft_btn = new QPushButton("Add", in_box);
    auto* browse_imgs_btn = new QPushButton("Add Images…", in_box);
    add_row->addWidget(path_draft_edit_, 1);
    add_row->addWidget(add_draft_btn);
    add_row->addWidget(browse_imgs_btn);
    in_layout->addLayout(add_row);

    inputs_list_ = new QListWidget(in_box);
    inputs_list_->setMinimumHeight(130);
    inputs_list_->installEventFilter(this);
    inputs_list_->setFocusPolicy(Qt::StrongFocus);
    inputs_list_->setTextElideMode(Qt::ElideMiddle);
    inputs_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    in_layout->addWidget(inputs_list_, 1);

    member_banner_label_ = new QLabel(in_box);
    member_banner_label_->setObjectName(QStringLiteral("stitchMemberBanner"));
    member_banner_label_->setWordWrap(true);
    member_banner_label_->setTextFormat(Qt::PlainText);
    member_banner_label_->hide();
    in_layout->addWidget(member_banner_label_);

    auto* order_row = new QHBoxLayout();
    auto* up_btn = new QPushButton("Up", in_box);
    auto* down_btn = new QPushButton("Down", in_box);
    auto* rev_btn = new QPushButton("Reverse", in_box);
    auto* rm_btn = new QPushButton("Remove", in_box);
    auto* clr_btn = new QPushButton("Clear", in_box);
    for (auto* b : {up_btn, down_btn, rev_btn, rm_btn, clr_btn}) order_row->addWidget(b);
    in_layout->addLayout(order_row);
    left_layout->addWidget(in_box, 1);

    // --- Parameters ---
    auto* form_box = new QGroupBox("Stitch Settings", left_panel);
    auto* form = new QFormLayout(form_box);
    form->setFieldGrowthPolicy(QFormLayout::ExpandingFieldsGrow);

    mode_combo_ = new QComboBox(form_box);
    mode_combo_->addItem("Canvas", QStringLiteral("canvas"));
    mode_combo_->addItem("Horizontal", QStringLiteral("horizontal"));
    mode_combo_->addItem("Vertical", QStringLiteral("vertical"));
    mode_combo_->addItem("Grid", QStringLiteral("grid"));
    mode_combo_->addItem("Panorama", QStringLiteral("panorama"));
    mode_combo_->addItem("Sequential", QStringLiteral("sequential"));
    mode_combo_->addItem("GIF", QStringLiteral("gif"));
    mode_combo_->setCurrentIndex(1);
    form->addRow("Mode", mode_combo_);

    spacing_spin_ = new QSpinBox(form_box);
    spacing_spin_->setRange(0, 4096);
    spacing_spin_->setSuffix(" px");
    form->addRow("Spacing", spacing_spin_);

    align_combo_ = new QComboBox(form_box);
    align_combo_->addItem("Default (Top/Center)", QStringLiteral("default"));
    align_combo_->addItem("Align Top/Left", QStringLiteral("top_left"));
    align_combo_->addItem("Align Bottom/Right", QStringLiteral("bottom_right"));
    align_combo_->addItem("Center", QStringLiteral("center"));
    align_combo_->addItem("Scaled (Grow Smallest)", QStringLiteral("scaled_grow"));
    align_combo_->addItem("Squish (Shrink Largest)", QStringLiteral("squish_shrink"));
    form->addRow("Alignment", align_combo_);

    gif_ms_spin_ = new QSpinBox(form_box);
    gif_ms_spin_->setRange(10, 10000);
    gif_ms_spin_->setValue(100);
    gif_ms_spin_->setSuffix(" ms");
    form->addRow("GIF frame delay", gif_ms_spin_);

    auto* grid_row = new QHBoxLayout();
    grid_rows_spin_ = new QSpinBox(form_box);
    grid_rows_spin_->setRange(0, 100);
    grid_rows_spin_->setSpecialValueText("Auto");
    grid_cols_spin_ = new QSpinBox(form_box);
    grid_cols_spin_->setRange(0, 100);
    grid_cols_spin_->setSpecialValueText("Auto");
    grid_row->addWidget(new QLabel("Rows:", form_box));
    grid_row->addWidget(grid_rows_spin_);
    grid_row->addWidget(new QLabel("Cols:", form_box));
    grid_row->addWidget(grid_cols_spin_);
    form->addRow("Grid layout", grid_row);

    pan_engine_combo_ = new QComboBox(form_box);
    pan_engine_combo_->addItem("ASP (default)", QStringLiteral("asp"));
    pan_engine_combo_->addItem("OpenCV Stitcher", QStringLiteral("opencv"));
    form->addRow("Panorama engine", pan_engine_combo_);

    pan_mode_combo_ = new QComboBox(form_box);
    pan_mode_combo_->addItem("Skip (non-adjacent overlap)", QStringLiteral("skip"));
    pan_mode_combo_->addItem("Adjacent (consecutive pairs)", QStringLiteral("adjacent"));
    form->addRow("Panorama matching", pan_mode_combo_);

    auto* out_row = new QHBoxLayout();
    out_dir_edit_ = new QLineEdit(form_box);
    out_dir_edit_->setPlaceholderText("Default: $ROGUE_PLAY_DATA/stitch");
    auto* browse_out_btn = new QPushButton("Browse…", form_box);
    out_row->addWidget(out_dir_edit_, 1);
    out_row->addWidget(browse_out_btn);
    form->addRow("Output folder", out_row);

    stem_edit_ = new QLineEdit(form_box);
    stem_edit_->setText("stitch");
    form->addRow("Output stem", stem_edit_);

    tier_combo_ = new QComboBox(form_box);
    tier_combo_->addItem("T0", QStringLiteral("T0"));
    tier_combo_->addItem("T1", QStringLiteral("T1"));
    tier_combo_->addItem("T2", QStringLiteral("T2"));
    form->addRow("Content tier", tier_combo_);

    catalog_check_ = new QCheckBox("Ingest into catalog", form_box);
    catalog_check_->setChecked(true);
    form->addRow("", catalog_check_);

    planned_label_ = new QLabel(form_box);
    form->addRow("Planned output", planned_label_);

    error_label_ = new QLabel(form_box);
    error_label_->setStyleSheet("color: #f87171;");
    error_label_->setWordWrap(true);
    error_label_->hide();
    form->addRow("", error_label_);

    left_layout->addWidget(form_box);

    auto* triage_box = new QGroupBox("Pre-composite triage", left_panel);
    auto* triage_layout = new QVBoxLayout(triage_box);
    triage_label_ = new QLabel("Preview components before writing a panorama.", triage_box);
    triage_label_->setObjectName(QStringLiteral("stitchTriageLabel"));
    triage_label_->setWordWrap(true);
    triage_list_ = new QListWidget(triage_box);
    triage_list_->setObjectName(QStringLiteral("stitchTriageStrip"));
    triage_list_->setMinimumHeight(90);
    triage_btn_ = new QPushButton("Preview Components", triage_box);
    drop_btn_ = new QPushButton("Drop Frame", triage_box);
    split_btn_ = new QPushButton("Split Cut", triage_box);
    pin_btn_ = new QPushButton("Pin Region", triage_box);
    auto* triage_actions = new QHBoxLayout();
    triage_actions->addWidget(triage_btn_);
    triage_actions->addWidget(drop_btn_);
    triage_actions->addWidget(split_btn_);
    triage_actions->addWidget(pin_btn_);
    triage_layout->addWidget(triage_label_);
    triage_layout->addWidget(triage_list_);
    triage_layout->addLayout(triage_actions);
    left_layout->addWidget(triage_box);

    // --- Actions ---
    auto* act_row = new QHBoxLayout();
    submit_btn_ = new QPushButton("Start Stitch", left_panel);
    cancel_btn_ = new QPushButton("Cancel", left_panel);
    cancel_btn_->setEnabled(false);
    workspace_btn_ = new QPushButton("Open in Stitch Workspace", left_panel);
    workspace_btn_->setEnabled(false);
    act_row->addWidget(submit_btn_);
    act_row->addWidget(cancel_btn_);
    act_row->addWidget(workspace_btn_);
    left_layout->addLayout(act_row);

    auto* act_row2 = new QHBoxLayout();
    inspect_btn_ = new QPushButton("Compare in Inspect", left_panel);
    inspect_btn_->setEnabled(false);
    copy_out_btn_ = new QPushButton("Copy Output Path", left_panel);
    copy_out_btn_->setEnabled(false);
    auto* refresh_recent_btn = new QPushButton("Refresh Recent", left_panel);
    act_row2->addWidget(inspect_btn_);
    act_row2->addWidget(copy_out_btn_);
    act_row2->addWidget(refresh_recent_btn);
    left_layout->addLayout(act_row2);

    left_scroll->setWidget(left_panel);
    splitter->addWidget(left_scroll);

    // ======================== RIGHT COLUMN: Output Preview & Recent Jobs ========================
    auto* right_panel = new QWidget(splitter);
    auto* right_layout = new QVBoxLayout(right_panel);
    ui::theme_gaps(right_panel, right_layout, "space_md", {"space_sm", "0", "0", "0"});

    auto* prev_box = new QGroupBox("Stitched Output Preview", right_panel);
    auto* prev_layout = new QVBoxLayout(prev_box);
    result_label_ = new QLabel("Add 2+ frames and click Start Stitch.", prev_box);
    result_label_->setWordWrap(true);
    prev_layout->addWidget(result_label_);

    preview_label_ = new QLabel("No stitch preview yet", prev_box);
    preview_label_->setAlignment(Qt::AlignCenter);
    preview_label_->setMinimumSize(360, 260);
    preview_label_->setStyleSheet("border: 1px solid rgba(255,255,255,0.12); background: rgba(0,0,0,0.25);");
    prev_layout->addWidget(preview_label_, 1);

    sidecar_label_ = new QLabel(prev_box);
    sidecar_label_->setWordWrap(true);
    sidecar_label_->setTextInteractionFlags(Qt::TextSelectableByMouse);
    prev_layout->addWidget(sidecar_label_);
    right_layout->addWidget(prev_box, 3);

    auto* rec_box = new QGroupBox("Recent Stitch Jobs", right_panel);
    auto* rec_layout = new QVBoxLayout(rec_box);
    recent_list_ = new QListWidget(rec_box);
    recent_list_->setTextElideMode(Qt::ElideRight);
    recent_list_->setHorizontalScrollBarPolicy(Qt::ScrollBarAlwaysOff);
    recent_list_->setMinimumHeight(140);
    rec_layout->addWidget(recent_list_, 1);
    right_layout->addWidget(rec_box, 2);

    splitter->addWidget(right_panel);
    splitter->setStretchFactor(0, 5);
    splitter->setStretchFactor(1, 5);
    splitter->setSizes({520, 520});
    root->addWidget(splitter, 1);

    poll_timer_.setInterval(450);
    connect(&poll_timer_, &QTimer::timeout, this, &StitchWidget::on_poll_active_job);

    connect(browse_imgs_btn, &QPushButton::clicked, this, &StitchWidget::on_add_images);
    connect(add_draft_btn, &QPushButton::clicked, this, &StitchWidget::on_add_draft);
    connect(up_btn, &QPushButton::clicked, this, &StitchWidget::on_move_up);
    connect(down_btn, &QPushButton::clicked, this, &StitchWidget::on_move_down);
    connect(rev_btn, &QPushButton::clicked, this, &StitchWidget::on_reverse_inputs);
    connect(rm_btn, &QPushButton::clicked, this, &StitchWidget::on_remove_input);
    connect(clr_btn, &QPushButton::clicked, this, &StitchWidget::on_clear_inputs);
    connect(browse_out_btn, &QPushButton::clicked, this, &StitchWidget::on_browse_out_dir);

    connect(mode_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &StitchWidget::on_control_changed);
    connect(spacing_spin_, qOverload<int>(&QSpinBox::valueChanged), this, &StitchWidget::on_control_changed);
    connect(align_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &StitchWidget::on_control_changed);
    connect(gif_ms_spin_, qOverload<int>(&QSpinBox::valueChanged), this, &StitchWidget::on_control_changed);
    connect(grid_rows_spin_, qOverload<int>(&QSpinBox::valueChanged), this, &StitchWidget::on_control_changed);
    connect(grid_cols_spin_, qOverload<int>(&QSpinBox::valueChanged), this, &StitchWidget::on_control_changed);
    connect(pan_engine_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &StitchWidget::on_control_changed);
    connect(pan_mode_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &StitchWidget::on_control_changed);
    connect(out_dir_edit_, &QLineEdit::textChanged, this, &StitchWidget::on_control_changed);
    connect(stem_edit_, &QLineEdit::textEdited, this, [this]() {
        state_.stem_touched = true;
        on_control_changed();
    });
    connect(tier_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &StitchWidget::on_control_changed);
    connect(catalog_check_, &QCheckBox::toggled, this, &StitchWidget::on_control_changed);

    connect(submit_btn_, &QPushButton::clicked, this, &StitchWidget::on_submit);
    connect(triage_btn_, &QPushButton::clicked, this, &StitchWidget::on_preview_triage);
    connect(drop_btn_, &QPushButton::clicked, this, &StitchWidget::on_drop_frame);
    connect(split_btn_, &QPushButton::clicked, this, &StitchWidget::on_split_cut);
    connect(pin_btn_, &QPushButton::clicked, this, &StitchWidget::on_pin_region);
    connect(triage_list_, &QListWidget::itemClicked, this, [this](QListWidgetItem*) { on_triage_row_clicked(); });
    connect(cancel_btn_, &QPushButton::clicked, this, &StitchWidget::on_cancel);
    connect(workspace_btn_, &QPushButton::clicked, this, &StitchWidget::on_open_workspace);
    connect(inspect_btn_, &QPushButton::clicked, this, &StitchWidget::on_open_inspect);
    connect(copy_out_btn_, &QPushButton::clicked, this, &StitchWidget::on_copy_output_path);
    connect(refresh_recent_btn, &QPushButton::clicked, this, &StitchWidget::refresh_recent_jobs);
    connect(recent_list_, &QListWidget::currentRowChanged, this, &StitchWidget::on_recent_job_selected);

    refresh_ui();
}

void StitchWidget::get_raw(const std::string& path,
                           std::function<void(bool, const QByteArray&, const QString&)> cb) {
    api_.get_bytes(QString::fromStdString(path), [cb = std::move(cb)](const rp::dashboard::ApiResponse& r) {
        cb(r.ok, r.raw_body, r.error);
    });
}

void StitchWidget::post_json_raw(const std::string& path, const std::string& body,
                                 std::function<void(bool, const std::string&, const QString&)> cb) {
    api_.post(QString::fromStdString(path), QByteArray::fromStdString(body),
              [cb = std::move(cb)](const rp::dashboard::ApiResponse& r) {
                  cb(r.ok, r.raw_body.toStdString(), r.error);
              });
}

StitchFormState StitchWidget::form_state() const {
    return state_;
}

void StitchWidget::set_form_state(const StitchFormState& state) {
    syncing_ = true;
    state_ = state;
    if (int idx = mode_combo_->findData(QString::fromStdString(to_string(state.mode))); idx >= 0) mode_combo_->setCurrentIndex(idx);
    spacing_spin_->setValue(state.spacing);
    if (int idx = align_combo_->findData(QString::fromStdString(to_string(state.alignment))); idx >= 0) align_combo_->setCurrentIndex(idx);
    gif_ms_spin_->setValue(state.gif_ms);
    grid_rows_spin_->setValue(state.grid_rows.value_or(0));
    grid_cols_spin_->setValue(state.grid_cols.value_or(0));
    if (int idx = pan_engine_combo_->findData(QString::fromStdString(to_string(state.pan_engine))); idx >= 0) pan_engine_combo_->setCurrentIndex(idx);
    if (int idx = pan_mode_combo_->findData(QString::fromStdString(to_string(state.pan_mode))); idx >= 0) pan_mode_combo_->setCurrentIndex(idx);
    out_dir_edit_->setText(QString::fromStdString(state.out_dir));
    stem_edit_->setText(QString::fromStdString(state.stem));
    if (int idx = tier_combo_->findData(QString::fromStdString(to_string(state.content_tier))); idx >= 0) tier_combo_->setCurrentIndex(idx);
    catalog_check_->setChecked(state.catalog);
    syncing_ = false;
    rebuild_inputs_list();
    refresh_ui();
}

void StitchWidget::apply_inputs_param(const std::string& inputs_param) {
    NavigationRequest req{"stitch", {{"inputs", inputs_param}}};
    apply_navigation_request(req);
}

void StitchWidget::fetch_extract_run_frames_http(const std::string& run_id,
                                                 const std::vector<std::string>& frame_ids,
                                                 bool append_mode) {
    const std::string url = "/extract/runs/" + rp::dashboard::json_util::url_encode(run_id) + "/frames";
    get_raw(url, [this, run_id, frame_ids, append_mode](bool ok, const QByteArray& bytes, const QString& err) {
        if (!ok) {
            emit status_message("Failed to load extract run frames: " + err);
            return;
        }
        apply_extract_run_frames_json(run_id, frame_ids, bytes.toStdString(), append_mode);
        emit status_message(QString("Loaded %1 frame(s) from extract run %2.")
                                .arg(state_.inputs.size())
                                .arg(QString::fromStdString(run_id)));
    });
}

void StitchWidget::apply_extract_run_frames_json(const std::string& run_id,
                                                 const std::vector<std::string>& frame_ids,
                                                 const std::string& json_text,
                                                 bool append_mode) {
    JsonValue parsed;
    if (!rp::dashboard::json_util::json_parse(json_text, parsed)) return;
    const auto refs = parse_extract_run_frames(parsed);
    std::vector<StitchInputItem> selected = select_frames_by_ids(refs, frame_ids);
    if (frame_ids.empty()) {
        selected.erase(std::remove_if(selected.begin(), selected.end(),
                                      [](const StitchInputItem& item) {
                                          return !is_supported_stitch_image_path(item.path);
                                      }),
                       selected.end());
    }
    const std::string src = parsed.find("source") ? parsed.find("source")->as_string() : run_id;
    apply_direct_items(std::move(selected), append_mode, src);
}

void StitchWidget::set_known_output_paths(const std::vector<std::string>& paths) {
    known_outputs_ = paths;
    refresh_ui();
}

void StitchWidget::apply_job_json(const std::string& json_text) {
    JsonValue parsed;
    if (!rp::dashboard::json_util::json_parse(json_text, parsed)) return;
    const JsonValue* job_val = parsed.find("job");
    active_job_ = StitchJobRecord::from_json(job_val && job_val->is_object() ? *job_val : parsed);
    if (active_job_->result.has_value() && !active_job_->result->output_path.empty()) {
        if (std::find(known_outputs_.begin(), known_outputs_.end(), active_job_->result->output_path) ==
            known_outputs_.end()) {
            known_outputs_.push_back(active_job_->result->output_path);
        }
    }
    if (active_job_->is_terminal()) {
        poll_timer_.stop();
    }
    refresh_ui();
    rebuild_triage_strip();
    update_preview_pixmap();
}

void StitchWidget::apply_recent_jobs_json(const std::string& json_text) {
    JsonValue parsed;
    if (!rp::dashboard::json_util::json_parse(json_text, parsed)) return;
    const JsonValue* arr = parsed.is_array() ? &parsed : parsed.find("jobs");
    if (!arr || !arr->is_array()) return;
    recent_jobs_.clear();
    std::set<std::string> known(known_outputs_.begin(), known_outputs_.end());
    for (const auto& item : *arr->as_array()) {
        if (!item.is_object()) continue;
        auto rec = StitchJobRecord::from_json(item);
        if (rec.kind != "stitch") continue;
        if (rec.result.has_value() && !rec.result->output_path.empty()) {
            known.insert(rec.result->output_path);
        }
        recent_jobs_.push_back(std::move(rec));
    }
    known_outputs_.assign(known.begin(), known.end());
    rebuild_recent_jobs_list();
    refresh_ui();
}

void StitchWidget::refresh_recent_jobs() {
    status_strip_->set_loading(QStringLiteral("Checking recent stitch jobs…"));
    ++in_flight_;
    get_raw("/jobs/pipeline?limit=50&summary=1", [this](bool ok, const QByteArray& bytes, const QString& poll_err) {
        if (!ok) {
            in_flight_ = 0;
            status_strip_->set_error(QStringLiteral("Job poll failed: %1").arg(poll_err));
            return;
        }
        if (in_flight_ > 0 && --in_flight_ == 0) status_strip_->settle();
        apply_recent_jobs_json(bytes.toStdString());
    });
}

void StitchWidget::submit_current_job() {
    on_submit();
}

void StitchWidget::submit_stitch_job_http(const std::string& json_body) {
    post_json_raw("/jobs/pipeline", json_body,
                  [this](bool ok, const std::string& resp, const QString& err) {
                      if (!ok) {
                          result_label_->setText("Stitch submit failed: " + err);
                          emit status_message("Stitch submit failed: " + err);
                          return;
                      }
                      apply_job_json(resp);
                      if (active_job_.has_value() && !active_job_->is_terminal()) {
                          poll_timer_.start();
                          emit status_message("Stitch job queued: " + QString::fromStdString(active_job_->id));
                      } else {
                          refresh_recent_jobs();
                      }
                  });
}

}  // namespace rp::dashboard::stitch
