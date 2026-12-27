#include "pan_labeler_detail.hpp"

#include "ui/frame/layout_store.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

#include <QAbstractItemView>
#include <QCheckBox>
#include <QComboBox>
#include <QFrame>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QThreadPool>
#include <QTimer>
#include <QVBoxLayout>

#include <algorithm>

namespace rp::dashboard::stitch {
namespace {

QPushButton* make_btn(QWidget* parent, const QString& text, const QString& name,
                      const char* role = nullptr, const QString& tip = {}) {
    auto* btn = new QPushButton(text, parent);
    btn->setObjectName(name);
    if (role && *role) btn->setProperty("role", QString::fromLatin1(role));
    if (!tip.isEmpty()) btn->setToolTip(tip);
    return btn;
}

QFrame* make_card(QWidget* parent, const QString& name) {
    auto* frame = new QFrame(parent);
    frame->setObjectName(name);
    frame->setProperty("card", true);
    frame->setFrameShape(QFrame::StyledPanel);
    return frame;
}

}  // namespace

PanLabelerWidget::PanLabelerWidget(QWidget* parent) : QWidget(parent) {
    setObjectName("panLabeler");
    setFocusPolicy(Qt::StrongFocus);
    pool_ = new QThreadPool(this);
    pool_->setMaxThreadCount(1);
    preview_bank_ = new PanLabelerPreviewBank(this);
    play_timer_ = new QTimer(this);
    connect(play_timer_, &QTimer::timeout, this, &PanLabelerWidget::on_playback_tick);

    auto* root = new QVBoxLayout(this);
    ui::theme_gaps(this, root, "space_sm", {"space_sm"});

    // ======================== TOP DECK: Source, Suggestions, Export ========================
    auto* deck = make_card(this, "panLabelerDeck");
    auto* deck_l = new QVBoxLayout(deck);
    ui::theme_gaps(deck, deck_l, "5", {"space_md", "space_sm"});

    auto* row1 = new QHBoxLayout();
    ui::theme_gaps(deck, row1, "space_sm");
    folder_edit_ = new QLineEdit(deck);
    folder_edit_->setObjectName("panLabelerFolder");
    folder_edit_->setPlaceholderText("Extracted frames folder (e.g. …/episode_512b5105/frames)");
    auto* browse = make_btn(deck, "Browse…", "panLabelerBrowseFolder");
    start_spin_ = new QSpinBox(deck);
    start_spin_->setRange(0, 1000000);
    start_spin_->setPrefix("#");
    end_spin_ = new QSpinBox(deck);
    end_spin_->setRange(-1, 1000000);
    end_spin_->setValue(-1);
    end_spin_->setSpecialValueText("last");
    auto* load_btn = make_btn(deck, "Load Frames", "panLabelerLoad", "primary",
                              "Scan top-level PNGs asynchronously (no main-thread hashing)");
    cancel_btn_ = make_btn(deck, "Cancel", "panLabelerCancel", "danger");
    cancel_btn_->setEnabled(false);
    cancel_btn_->hide();
    row1->addWidget(new QLabel("Frames", deck));
    row1->addWidget(folder_edit_, 3);
    row1->addWidget(browse);
    row1->addWidget(new QLabel("Slice", deck));
    row1->addWidget(start_spin_);
    row1->addWidget(new QLabel("–", deck));
    row1->addWidget(end_spin_);
    row1->addWidget(load_btn);
    row1->addWidget(cancel_btn_);
    deck_l->addLayout(row1);

    auto* row2 = new QHBoxLayout();
    ui::theme_gaps(deck, row2, "space_sm");
    suggestions_edit_ = new QLineEdit(deck);
    suggestions_edit_->setObjectName("panLabelerSuggestionsPath");
    suggestions_edit_->setPlaceholderText(
        "Candidate suggestions (.csv / .json, e.g. eligibility.csv — filtered by folder_hash)");
    auto* browse_sug = make_btn(deck, "Pick…", "panLabelerBrowseSuggestions", nullptr,
                                "Choose a candidate CSV/JSON file");
    auto* sug_btn = make_btn(deck, "Load candidate suggestions", "panLabelerLoadSuggestions",
                             nullptr, "Load or reload candidate pan spans for the active folder_hash");
    export_dir_edit_ = new QLineEdit(QString::fromStdString(pan_labeler_default_dir()), deck);
    export_dir_edit_->setObjectName("panLabelerExportDir");
    auto* browse_exp = make_btn(deck, "Dir…", "panLabelerBrowseExport");
    auto* load_json_btn = make_btn(deck, "Load JSON", "panLabelerLoadJson");
    save_btn_ = make_btn(deck, "Save JSON", "panLabelerSave", "primary",
                         "Hash only marked frames and save anonymized <folder_hash>.json (Ctrl+S)");
    row2->addWidget(new QLabel("Candidates", deck));
    row2->addWidget(suggestions_edit_, 2);
    row2->addWidget(browse_sug);
    row2->addWidget(sug_btn);
    ui::theme_add_space(deck, row2, "space_md");
    row2->addWidget(new QLabel("Export", deck));
    row2->addWidget(export_dir_edit_, 2);
    row2->addWidget(browse_exp);
    row2->addWidget(load_json_btn);
    row2->addWidget(save_btn_);
    deck_l->addLayout(row2);

    // KPI & persistent feedback strip
    auto* meta_row = new QHBoxLayout();
    ui::theme_gaps(deck, meta_row, "space_md");
    kpi_hash_ = new QLabel("Hash: —", deck);
    kpi_hash_->setObjectName("panLabelerKpiHash");
    ui::set_chip_tone(kpi_hash_, "muted");
    kpi_counts_ = new QLabel("0 frames · 0 cuts · 0 pans · 0 suggestions", deck);
    kpi_counts_->setObjectName("panLabelerKpiCounts");
    ui::set_label_tone(kpi_counts_, "secondary");
    kpi_dirty_ = new QLabel("Ready", deck);
    kpi_dirty_->setObjectName("panLabelerKpiDirty");
    ui::set_chip_tone(kpi_dirty_, "muted");
    load_existing_btn_ = make_btn(deck, "Load existing labels", "panLabelerLoadExisting", "ghost");
    load_existing_btn_->hide();
    progress_ = new QProgressBar(deck);
    progress_->setObjectName("panLabelerProgress");
    progress_->setRange(0, 0);
    progress_->setMaximumWidth(200);
    progress_->setTextVisible(true);
    progress_->hide();
    meta_row->addWidget(kpi_hash_);
    meta_row->addWidget(kpi_counts_, 1);
    meta_row->addWidget(load_existing_btn_);
    meta_row->addWidget(progress_);
    meta_row->addWidget(kpi_dirty_);
    deck_l->addLayout(meta_row);

    feedback_banner_ = new QLabel(
        "Load an extracted frames folder to begin. Candidate suggestions are filtered to match the loaded folder hash.",
        deck);
    feedback_banner_->setObjectName("panLabelerBanner");
    feedback_banner_->setWordWrap(true);
    ui::set_boxed_tone(feedback_banner_, "info");
    deck_l->addWidget(feedback_banner_);
    root->addWidget(deck);

    // ======================== MAIN SPLITTER: Viewport + Triage Dock ========================
    auto* split = new QSplitter(Qt::Horizontal, this);

    // --- Left/Center: Viewport + Primary Action Toolbar ---
    auto* stage_wrap = new QWidget(split);
    auto* stage_l = new QVBoxLayout(stage_wrap);
    ui::theme_gaps(stage_wrap, stage_l, "5", {"0"});

    auto* tools = new QHBoxLayout();
    ui::theme_gaps(stage_wrap, tools, "space_xs");
    view_mode_combo_ = new QComboBox(stage_wrap);
    view_mode_combo_->setObjectName("panLabelerViewMode");
    view_mode_combo_->addItem("Side-by-Side (1)", static_cast<int>(ViewMode::SideBySide));
    view_mode_combo_->addItem("Single Frame (2)", static_cast<int>(ViewMode::Single));
    view_mode_combo_->addItem("Onion-Skin 50/50 (3)", static_cast<int>(ViewMode::OnionSkin));
    view_mode_combo_->addItem("Motion Diff ×3 (4)", static_cast<int>(ViewMode::MotionDiff));
    side_by_side_chk_ = new QCheckBox("i | i+1", stage_wrap);
    side_by_side_chk_->setObjectName("panLabelerSideBySide");
    side_by_side_chk_->setChecked(true);
    side_by_side_chk_->setToolTip("Show consecutive frames side-by-side");

    auto* prev_btn = make_btn(stage_wrap, "◀ Prev (A)", "panLabelerPrev");
    play_btn_ = make_btn(stage_wrap, "▶ Play (Space)", "panLabelerPlay");
    auto* next_btn = make_btn(stage_wrap, "Next (D) ▶", "panLabelerNext");
    fps_combo_ = new QComboBox(stage_wrap);
    fps_combo_->addItem("6 fps", 6);
    fps_combo_->addItem("8 fps", 8);
    fps_combo_->addItem("12 fps", 12);
    fps_combo_->addItem("24 fps", 24);
    fps_combo_->setCurrentIndex(1);
    loop_span_chk_ = new QCheckBox("Loop span (L)", stage_wrap);
    loop_span_chk_->setObjectName("panLabelerLoopSpan");

    tools->addWidget(view_mode_combo_);
    tools->addWidget(side_by_side_chk_);
    ui::theme_add_space(stage_wrap, tools, "space_sm");
    tools->addWidget(prev_btn);
    tools->addWidget(play_btn_);
    tools->addWidget(next_btn);
    tools->addWidget(fps_combo_);
    tools->addWidget(loop_span_chk_);
    tools->addStretch(1);
    stage_l->addLayout(tools);

    auto* mark_bar = new QHBoxLayout();
    ui::theme_gaps(stage_wrap, mark_bar, "space_xs");
    cut_btn_ = make_btn(stage_wrap, "✂ Cut after #i (C)", "panLabelerToggleCut", nullptr,
                        "Toggle a scene cut barrier between current frame i and frame i+1");
    auto* start_btn = make_btn(stage_wrap, "[ Start", "panLabelerSetStart", nullptr,
                               "Set active pan span start ([)");
    auto* end_btn = make_btn(stage_wrap, "] End", "panLabelerSetEnd", nullptr,
                             "Set active pan span end (])");
    clear_span_btn_ = make_btn(stage_wrap, "Clear", "panLabelerClearSpan", "ghost",
                               "Clear active draft span (Esc)");
    commit_v_btn_ = make_btn(stage_wrap, "↕ Commit Vertical (V)", "panLabelerCommitV", nullptr,
                             "Commit active [start..end] span as a vertical pan");
    commit_h_btn_ = make_btn(stage_wrap, "↔ Commit Horizontal (H)", "panLabelerCommitH", nullptr,
                             "Commit active [start..end] span as a horizontal pan");
    undo_btn_ = make_btn(stage_wrap, "↶ Undo (Z)", "panLabelerUndo", "ghost",
                         "Undo last cut/pan/suggestion edit");
    undo_btn_->setEnabled(false);
    mark_bar->addWidget(cut_btn_);
    ui::theme_add_space(stage_wrap, mark_bar, "space_sm");
    mark_bar->addWidget(start_btn);
    mark_bar->addWidget(end_btn);
    mark_bar->addWidget(clear_span_btn_);
    mark_bar->addWidget(commit_v_btn_);
    mark_bar->addWidget(commit_h_btn_);
    mark_bar->addStretch(1);
    mark_bar->addWidget(undo_btn_);
    stage_l->addLayout(mark_bar);

    // Consecutive frame stage with interactive Cut Seam Gutter
    auto* preview_box = new QWidget(stage_wrap);
    auto* preview_layout = new QHBoxLayout(preview_box);
    ui::theme_gaps(preview_box, preview_layout, "space_xs", {"0"});

    auto* left_card = new QWidget(preview_box);
    auto* left_l = new QVBoxLayout(left_card);
    ui::theme_gaps(left_card, left_l, "space_xxs", {"0"});
    preview_left_header_ = new QLabel("Frame #—", left_card);
    ui::set_caption(preview_left_header_, "secondary");
    preview_ = new QLabel("Load a frames folder to label pans and cuts.", left_card);
    preview_->setObjectName("panLabelerPreview");
    preview_->setAlignment(Qt::AlignCenter);
    preview_->setMinimumSize(220, 220);
    preview_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    preview_->setStyleSheet(
        "border: 1px solid rgba(255,255,255,0.14); background: rgba(0,0,0,0.28);");
    left_l->addWidget(preview_left_header_);
    left_l->addWidget(preview_, 1);

    cut_gutter_ = make_btn(preview_box, "✂\nC", "panLabelerCutGutter", nullptr,
                           "Click or press C to toggle a scene cut between Frame #i and Frame #i+1");
    cut_gutter_->setFixedWidth(34);
    cut_gutter_->setSizePolicy(QSizePolicy::Fixed, QSizePolicy::Expanding);

    preview_right_card_ = new QWidget(preview_box);
    auto* right_l = new QVBoxLayout(preview_right_card_);
    ui::theme_gaps(preview_right_card_, right_l, "space_xxs", {"0"});
    preview_right_header_ = new QLabel("Next #—", preview_right_card_);
    ui::set_caption(preview_right_header_, "secondary");
    preview_next_ = new QLabel(preview_right_card_);
    preview_next_->setObjectName("panLabelerPreviewNext");
    preview_next_->setAlignment(Qt::AlignCenter);
    preview_next_->setMinimumSize(220, 220);
    preview_next_->setSizePolicy(QSizePolicy::Ignored, QSizePolicy::Ignored);
    preview_next_->setStyleSheet(
        "border: 1px solid rgba(255,255,255,0.14); background: rgba(0,0,0,0.28);");
    right_l->addWidget(preview_right_header_);
    right_l->addWidget(preview_next_, 1);

    preview_layout->addWidget(left_card, 1);
    preview_layout->addWidget(cut_gutter_);
    preview_layout->addWidget(preview_right_card_, 1);
    stage_l->addWidget(preview_box, 1);
    split->addWidget(stage_wrap);

    // --- Right Dock: Active Draft + Candidate Triage + Marks Table ---
    auto* side = new QWidget(split);
    auto* side_l = new QVBoxLayout(side);
    ui::theme_gaps(side, side_l, "space_sm", {"space_xs", "0", "0", "0"});

    auto* draft_card = make_card(side, "panLabelerDraftCard");
    auto* draft_l = new QVBoxLayout(draft_card);
    ui::theme_gaps(draft_card, draft_l, "3", {"space_md", "space_sm"});
    draft_card_label_ = new QLabel("Active pan draft: set [ Start and ] End, then V or H.", draft_card);
    draft_card_label_->setWordWrap(true);
    ui::set_label_tone(draft_card_label_, "secondary");
    draft_l->addWidget(draft_card_label_);
    side_l->addWidget(draft_card);

    auto* triage_card = make_card(side, "panLabelerTriageCard");
    auto* triage_l = new QVBoxLayout(triage_card);
    ui::theme_gaps(triage_card, triage_l, "space_xs", {"space_md", "space_sm"});
    triage_summary_ = new QLabel("Candidate triage: no suggestions loaded.", triage_card);
    triage_summary_->setObjectName("panLabelerTriageSummary");
    triage_summary_->setWordWrap(true);
    triage_l->addWidget(triage_summary_);

    auto* nav_sug_row = new QHBoxLayout();
    ui::theme_gaps(triage_card, nav_sug_row, "space_xs");
    prev_sug_btn_ = make_btn(triage_card, "◀ Prev Sug (P)", "panLabelerPrevSug");
    next_sug_btn_ = make_btn(triage_card, "Next Sug (N) ▶", "panLabelerNextSug");
    preview_end_btn_ = make_btn(triage_card, "Jump End", "panLabelerJumpSugEnd", "ghost",
                                "Toggle between start and end frame of the active suggestion");
    nav_sug_row->addWidget(prev_sug_btn_);
    nav_sug_row->addWidget(next_sug_btn_);
    nav_sug_row->addWidget(preview_end_btn_);
    triage_l->addLayout(nav_sug_row);

    auto* act_sug_row = new QHBoxLayout();
    ui::theme_gaps(triage_card, act_sug_row, "space_xs");
    accept_v_btn_ = make_btn(triage_card, "✓ Vert (Shift+V)", "panLabelerAcceptV", nullptr,
                             "Accept suggestion as vertical pan and advance");
    accept_h_btn_ = make_btn(triage_card, "✓ Horiz (Shift+H)", "panLabelerAcceptH", nullptr,
                             "Accept suggestion as horizontal pan and advance");
    accept_btn_ = make_btn(triage_card, "✓ Accept (Y)", "panLabelerAccept", nullptr,
                           "Accept suggestion using its axis (defaults to horizontal) and advance");
    act_sug_row->addWidget(accept_v_btn_);
    act_sug_row->addWidget(accept_h_btn_);
    act_sug_row->addWidget(accept_btn_);
    triage_l->addLayout(act_sug_row);

    auto* act_sug_row2 = new QHBoxLayout();
    ui::theme_gaps(triage_card, act_sug_row2, "space_xs");
    trim_btn_ = make_btn(triage_card, "[ ] Trim (T)", "panLabelerTrim", nullptr,
                         "Copy suggestion into active span; committing V/H replaces it");
    reject_btn_ = make_btn(triage_card, "✕ Reject (X)", "panLabelerReject", "danger",
                           "Dismiss suggestion and advance");
    act_sug_row2->addWidget(trim_btn_);
    act_sug_row2->addWidget(reject_btn_);
    triage_l->addLayout(act_sug_row2);
    side_l->addWidget(triage_card);

    auto* list_head = new QHBoxLayout();
    ui::theme_gaps(side, list_head, "space_sm");
    filter_combo_ = new QComboBox(side);
    filter_combo_->setObjectName("panLabelerFilterMode");
    filter_combo_->addItem("All marks & suggestions", 0);
    filter_combo_->addItem("Suggestions only", 1);
    filter_combo_->addItem("Confirmed pans only", 2);
    filter_combo_->addItem("Cuts only", 3);
    del_btn_ = make_btn(side, "Delete (Del)", "panLabelerDelete", "ghost");
    list_head->addWidget(filter_combo_, 1);
    list_head->addWidget(del_btn_);
    side_l->addLayout(list_head);

    marks_table_ = new QTableWidget(0, 4, side);
    marks_table_->setObjectName("panLabelerList");
    marks_table_->setHorizontalHeaderLabels({"Kind", "Start", "End", "Axis / Note"});
    marks_table_->verticalHeader()->setVisible(false);
    marks_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    marks_table_->setSelectionMode(QAbstractItemView::SingleSelection);
    marks_table_->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
    marks_table_->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
    marks_table_->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
    marks_table_->horizontalHeader()->setStretchLastSection(true);
    side_l->addWidget(marks_table_, 1);

    split->addWidget(side);
    split->setStretchFactor(0, 4);
    split->setStretchFactor(1, 2);
    root->addWidget(split, 1);

    // ======================== BOTTOM TIMELINE: Overview + Scrubber + Filmstrip ========================
    filmstrip_ = new PanLabelerFilmstrip(this);
    filmstrip_->setObjectName("panLabelerFilmstrip");
    filmstrip_->setFixedHeight(136);

    overview_bar_ = new PanLabelerOverviewBar(this, pan_film_of(filmstrip_));
    overview_bar_->setObjectName("panLabelerOverview");
    root->addWidget(overview_bar_);

    auto* scrub_row = new QHBoxLayout();
    ui::theme_gaps(this, scrub_row, "space_sm");
    frame_label_ = new QLabel("frame 0 / 0", this);
    frame_label_->setObjectName("panLabelerFrameLabel");
    jump_spin_ = new QSpinBox(this);
    jump_spin_->setObjectName("panLabelerJumpSpin");
    jump_spin_->setRange(0, 0);
    jump_spin_->setPrefix("#");
    jump_spin_->setMaximumWidth(86);
    scrubber_ = new QSlider(Qt::Horizontal, this);
    scrubber_->setObjectName("panLabelerScrubber");
    scrubber_->setRange(0, 0);
    auto* prev_cut = make_btn(this, "◀ Cut", "panLabelerPrevCut", "ghost");
    auto* next_cut = make_btn(this, "Cut ▶", "panLabelerNextCut", "ghost");
    span_label_ = new QLabel("span —", this);
    span_label_->setObjectName("panLabelerSpanLabel");
    scrub_row->addWidget(frame_label_);
    scrub_row->addWidget(jump_spin_);
    scrub_row->addWidget(scrubber_, 1);
    scrub_row->addWidget(prev_cut);
    scrub_row->addWidget(next_cut);
    scrub_row->addWidget(span_label_);
    root->addLayout(scrub_row);

    auto* film_row = new QHBoxLayout();
    ui::theme_gaps(this, film_row, "space_sm");
    film_mode_combo_ = new QComboBox(this);
    film_mode_combo_->setObjectName("panLabelerFilmMode");
    film_mode_combo_->addItem("Continuous strip", "continuous");
    film_mode_combo_->addItem("N frames", "paged");
    film_page_spin_ = new QSpinBox(this);
    film_page_spin_->setObjectName("panLabelerPageSize");
    film_page_spin_->setRange(1, 10000);
    film_page_spin_->setValue(64);
    film_page_spin_->setPrefix("N ");
    film_prev_page_ = make_btn(this, "◀ Page", "panLabelerPrevPage", "ghost");
    film_next_page_ = make_btn(this, "Page ▶", "panLabelerNextPage", "ghost");
    film_page_label_ = new QLabel("continuous strip", this);
    film_page_label_->setObjectName("panLabelerPageLabel");
    ui::set_caption(film_page_label_, "muted");
    film_row->addWidget(new QLabel("Filmstrip", this));
    film_row->addWidget(film_mode_combo_);
    film_row->addWidget(film_page_spin_);
    film_row->addWidget(film_prev_page_);
    film_row->addWidget(film_next_page_);
    film_row->addWidget(film_page_label_);
    film_row->addStretch(1);
    root->addLayout(film_row);

    root->addWidget(filmstrip_);

    status_ = new QLabel(
        "Keys: A/D or ←/→ frame (Shift ±10) · Space play · 1–4 view · C cut · [ ] span · V/H commit · "
        "N/P suggest · Shift+V/H accept · T trim · X reject · Z undo · Ctrl+S save",
        this);
    status_->setObjectName("panLabelerStatus");
    ui::set_caption(status_, "muted");
    status_->setWordWrap(true);
    root->addWidget(status_);

    // ======================== WIRING ========================
    connect(browse, &QPushButton::clicked, this, &PanLabelerWidget::browse_folder);
    connect(browse_exp, &QPushButton::clicked, this, &PanLabelerWidget::browse_export_dir);
    connect(browse_sug, &QPushButton::clicked, this, &PanLabelerWidget::browse_suggestions);
    connect(folder_edit_, &QLineEdit::returnPressed, this, &PanLabelerWidget::load_folder);
    connect(suggestions_edit_, &QLineEdit::returnPressed, this, &PanLabelerWidget::load_suggestions);
    connect(load_btn, &QPushButton::clicked, this, &PanLabelerWidget::load_folder);
    connect(sug_btn, &QPushButton::clicked, this, &PanLabelerWidget::load_suggestions);
    connect(save_btn_, &QPushButton::clicked, this, &PanLabelerWidget::save_labels);
    connect(load_json_btn, &QPushButton::clicked, this, &PanLabelerWidget::load_labels);
    connect(load_existing_btn_, &QPushButton::clicked, this,
            &PanLabelerWidget::load_existing_for_folder);
    connect(cancel_btn_, &QPushButton::clicked, this, &PanLabelerWidget::cancel_work);

    connect(prev_btn, &QPushButton::clicked, this, [this] { jump_to(session_.current_idx - 1); });
    connect(next_btn, &QPushButton::clicked, this, [this] { jump_to(session_.current_idx + 1); });
    connect(play_btn_, &QPushButton::clicked, this, &PanLabelerWidget::toggle_playback);
    connect(fps_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        playback_fps_ = std::max(1, fps_combo_->currentData().toInt());
        if (play_timer_->isActive()) play_timer_->setInterval(1000 / playback_fps_);
    });
    connect(loop_span_chk_, &QCheckBox::toggled, this, [this](bool on) { loop_span_ = on; });
    connect(prev_cut, &QPushButton::clicked, this, [this] { step_cut(-1); });
    connect(next_cut, &QPushButton::clicked, this, [this] { step_cut(1); });
    connect(cut_btn_, &QPushButton::clicked, this, &PanLabelerWidget::toggle_cut);
    connect(cut_gutter_, &QPushButton::clicked, this, &PanLabelerWidget::toggle_cut);
    connect(start_btn, &QPushButton::clicked, this, &PanLabelerWidget::set_span_start);
    connect(end_btn, &QPushButton::clicked, this, &PanLabelerWidget::set_span_end);
    connect(clear_span_btn_, &QPushButton::clicked, this, &PanLabelerWidget::clear_span);
    connect(commit_v_btn_, &QPushButton::clicked, this, [this] { commit_axis("vertical"); });
    connect(commit_h_btn_, &QPushButton::clicked, this, [this] { commit_axis("horizontal"); });
    connect(undo_btn_, &QPushButton::clicked, this, &PanLabelerWidget::undo);
    connect(side_by_side_chk_, &QCheckBox::toggled, this, &PanLabelerWidget::set_side_by_side);
    connect(view_mode_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        set_view_mode(static_cast<ViewMode>(view_mode_combo_->currentData().toInt()));
    });

    connect(film_mode_combo_, &QComboBox::currentIndexChanged, this, [this](int) {
        set_filmstrip_paged(film_mode_combo_->currentData().toString() == "paged");
    });
    connect(film_page_spin_, &QSpinBox::valueChanged, this,
            &PanLabelerWidget::set_filmstrip_page_size);
    connect(film_prev_page_, &QPushButton::clicked, this, [this] { step_filmstrip_page(-1); });
    connect(film_next_page_, &QPushButton::clicked, this, [this] { step_filmstrip_page(1); });

    connect(scrubber_, &QSlider::valueChanged, this, [this](int value) {
        if (!syncing_scrubber_) jump_to(value);
    });
    connect(jump_spin_, &QSpinBox::valueChanged, this, [this](int value) {
        if (!syncing_scrubber_) jump_to(value);
    });
    connect(filter_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
        filter_mode_ = filter_combo_->currentData().toInt();
        refresh_lists();
    });
    connect(prev_sug_btn_, &QPushButton::clicked, this, [this] { step_suggestion(-1); });
    connect(next_sug_btn_, &QPushButton::clicked, this, [this] { step_suggestion(1); });
    connect(preview_end_btn_, &QPushButton::clicked, this, [this] {
        const int idx = active_suggestion_index();
        if (idx < 0) return;
        const auto& s = session_.suggestions[static_cast<size_t>(idx)];
        jump_to(session_.current_idx == s.end_idx ? s.start_idx : s.end_idx);
    });
    connect(accept_btn_, &QPushButton::clicked, this, [this] { accept_selected_suggestion(); });
    connect(accept_v_btn_, &QPushButton::clicked, this,
            [this] { accept_selected_suggestion("vertical"); });
    connect(accept_h_btn_, &QPushButton::clicked, this,
            [this] { accept_selected_suggestion("horizontal"); });
    connect(trim_btn_, &QPushButton::clicked, this, [this] { trim_selected_suggestion(); });
    connect(reject_btn_, &QPushButton::clicked, this, [this] { reject_selected_suggestion(); });
    connect(del_btn_, &QPushButton::clicked, this, [this] { delete_selected(); });
    connect(marks_table_, &QTableWidget::cellClicked, this,
            [this](int row, int) { jump_from_row(row); });
    connect(marks_table_, &QTableWidget::currentCellChanged, this,
            [this](int, int, int, int) { refresh_triage_bar(); });
    connect(marks_table_, &QTableWidget::cellChanged, this,
            [this](int row, int) { apply_inline_edit(row); });

    const QString saved_mode = rp::dashboard::common::LayoutStore::load_filter_string(
        "stitch-workspace", "pan_labeler_film_mode", "continuous");
    filmstrip_page_size_ = std::clamp(
        rp::dashboard::common::LayoutStore::load_filter_int("stitch-workspace",
                                                            "pan_labeler_page_size", 64),
        1, 10000);
    filmstrip_paged_ = saved_mode == "paged";
    const QString saved_sug = rp::dashboard::common::LayoutStore::load_filter_string(
        "stitch-workspace", "pan_labeler_suggestions_path", "");
    if (!saved_sug.isEmpty()) suggestions_edit_->setText(saved_sug);

    apply_filmstrip_settings();
    refresh_kpis();
    refresh_triage_bar();
    refresh_cut_gutter();
}

PanLabelerWidget::~PanLabelerWidget() {
    stop_playback();
    cancel_.store(true);
    ++work_generation_;
    if (pool_) {
        pool_->clear();
        pool_->waitForDone();
    }
}

void StitchWorkspaceWidget::build_pan_labeler_tab() {
    pan_labeler_ = new PanLabelerWidget(tabs_);
    tabs_->addTab(pan_labeler_, "6. Pan & Cut Labeler");
    sync_panorama_chrome();
}

}  // namespace rp::dashboard::stitch
