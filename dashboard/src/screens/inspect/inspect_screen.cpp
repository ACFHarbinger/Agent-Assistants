#include "inspect_screen.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFont>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QJsonObject>
#include <QKeyEvent>
#include <QLabel>
#include <QLineEdit>
#include <QMouseEvent>
#include <QPainter>
#include <QPointer>
#include <QPushButton>
#include <QSignalBlocker>
#include <QSlider>
#include <QSpinBox>
#include <QTimer>
#include <QUrl>
#include <QUrlQuery>
#include <QVBoxLayout>
#include <QWheelEvent>

#include <algorithm>
#include <cmath>
#include <cstring>

#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::inspect {

InspectWidget::InspectWidget(QWidget* parent) : QWidget(parent) {
    decode_pool_.setMaxThreadCount(2);  // one per side
    build_ui();
}

InspectWidget::~InspectWidget() { drop_loads(); }

void InspectWidget::build_ui() {
    auto* root = new QVBoxLayout(this);
    ui::theme_gaps(this, root, nullptr, {"space_md"});

    // Source bar
    auto* src_row = new QHBoxLayout();
    a_edit_ = new QLineEdit(this);
    a_edit_->setPlaceholderText("Image A (root:path or local file)");
    auto* browse_a = new QPushButton("A…", this);
    browse_a->setObjectName("inspectBrowseA");
    b_edit_ = new QLineEdit(this);
    b_edit_->setPlaceholderText("Image B (root:path or local file)");
    auto* browse_b = new QPushButton("B…", this);
    browse_b->setObjectName("inspectBrowseB");
    auto* load_btn = new QPushButton("Load", this);
    load_btn->setObjectName("inspectLoad");
    src_row->addWidget(new QLabel("A:", this));
    src_row->addWidget(a_edit_, 1);
    src_row->addWidget(browse_a);
    src_row->addWidget(new QLabel("B:", this));
    src_row->addWidget(b_edit_, 1);
    src_row->addWidget(browse_b);
    src_row->addWidget(load_btn);
    root->addLayout(src_row);

    // Mode & View bar (mode-specific controls show/hide cleanly per active mode)
    auto* mode_row = new QHBoxLayout();
    mode_combo_ = new QComboBox(this);
    for (const auto& [m, label] : all_modes()) {
        mode_combo_->addItem(QString::fromStdString(label), QString::fromStdString(mode_id(m)));
    }
    auto* fit_btn = new QPushButton("Fit", this);
    fit_btn->setObjectName("inspectFit");
    auto* one_btn = new QPushButton("1:1", this);
    one_btn->setObjectName("inspectActualSize");

    swipe_label_ = new QLabel("Swipe:", this);
    swipe_slider_ = new QSlider(Qt::Horizontal, this);
    swipe_slider_->setRange(0, 100);
    swipe_slider_->setValue(50);
    swipe_slider_->setMaximumWidth(180);
    swipe_pct_label_ = new QLabel("50%", this);

    blink_interval_label_ = new QLabel("Interval:", this);
    blink_interval_spin_ = new QSpinBox(this);
    blink_interval_spin_->setRange(kBlinkIntervalMinMs, kBlinkIntervalMaxMs);
    blink_interval_spin_->setSingleStep(100);
    blink_interval_spin_->setValue(kBlinkIntervalDefaultMs);
    blink_interval_spin_->setSuffix(" ms");
    blink_auto_btn_ = new QPushButton("Auto", this);
    blink_auto_btn_->setCheckable(true);
    blink_auto_btn_->setChecked(true);
    blink_flip_btn_ = new QPushButton("Flip (Space)", this);

    diff_style_label_ = new QLabel("Diff:", this);
    diff_style_combo_ = new QComboBox(this);
    diff_style_combo_->addItem("Heatmap", QString::fromStdString(diff_style_id(DiffStyle::Heatmap)));
    diff_style_combo_->addItem("Abs diff", QString::fromStdString(diff_style_id(DiffStyle::AbsDiff)));
    diff_gain_label_ = new QLabel("Gain:", this);
    gain_spin_ = new QSpinBox(this);
    gain_spin_->setRange(1, 16);
    gain_spin_->setValue(4);
    gain_spin_->setSuffix("x");
    diff_underlay_check_ = new QCheckBox("Dim A", this);
    diff_underlay_check_->setChecked(true);

    edge_style_label_ = new QLabel("Edges:", this);
    edge_style_combo_ = new QComboBox(this);
    edge_style_combo_->addItem("Overlay (A cyan / B coral)", QString::fromStdString(edge_style_id(EdgeStyle::Overlay)));
    edge_style_combo_->addItem("Edge diff (|A-B|)", QString::fromStdString(edge_style_id(EdgeStyle::Diff)));
    edge_style_combo_->addItem("Edges A", QString::fromStdString(edge_style_id(EdgeStyle::A)));
    edge_style_combo_->addItem("Edges B", QString::fromStdString(edge_style_id(EdgeStyle::B)));

    mode_row->addWidget(new QLabel("Mode:", this));
    mode_row->addWidget(mode_combo_);
    mode_row->addWidget(fit_btn);
    mode_row->addWidget(one_btn);
    mode_row->addWidget(swipe_label_);
    mode_row->addWidget(swipe_slider_);
    mode_row->addWidget(swipe_pct_label_);
    mode_row->addWidget(blink_interval_label_);
    mode_row->addWidget(blink_interval_spin_);
    mode_row->addWidget(blink_auto_btn_);
    mode_row->addWidget(blink_flip_btn_);
    mode_row->addWidget(diff_style_label_);
    mode_row->addWidget(diff_style_combo_);
    mode_row->addWidget(diff_gain_label_);
    mode_row->addWidget(gain_spin_);
    mode_row->addWidget(diff_underlay_check_);
    mode_row->addWidget(edge_style_label_);
    mode_row->addWidget(edge_style_combo_);
    mode_row->addStretch(1);
    root->addLayout(mode_row);

    // Canvas
    canvas_ = new InspectCanvasWidget(this);
    root->addWidget(canvas_, 1);

    metrics_label_ = new QLabel("Load Image A and Image B to compare.", this);
    probe_label_ = new QLabel(this);
    metrics_label_->setWordWrap(true);
    root->addWidget(metrics_label_);
    root->addWidget(probe_label_);

    // Rating / verdict bar (rates Image B against Image A)
    auto* rate_row = new QHBoxLayout();
    score_combo_ = new QComboBox(this);
    const auto& labels = score_labels();
    for (size_t i = 0; i < labels.size(); ++i) {
        score_combo_->addItem(QString("%1 — %2").arg(i).arg(QString::fromStdString(labels[i])), static_cast<int>(i));
    }
    score_combo_->setCurrentIndex(2);
    note_edit_ = new QLineEdit(this);
    note_edit_->setPlaceholderText("Verdict note for B…");
    auto* keep_btn = new QPushButton("Keep B", this);
    keep_btn->setObjectName("inspectKeep");
    auto* maybe_btn = new QPushButton("Maybe B", this);
    maybe_btn->setObjectName("inspectMaybe");
    auto* reject_btn = new QPushButton("Reject B", this);
    reject_btn->setObjectName("inspectReject");
    rate_row->addWidget(new QLabel("Score:", this));
    rate_row->addWidget(score_combo_);
    rate_row->addWidget(note_edit_, 1);
    rate_row->addWidget(keep_btn);
    rate_row->addWidget(maybe_btn);
    rate_row->addWidget(reject_btn);
    root->addLayout(rate_row);

    status_label_ = new QLabel(this);
    root->addWidget(status_label_);
    status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
    root->insertWidget(0, status_strip_);
    one_side_timer_ = new QTimer(this);
    one_side_timer_->setSingleShot(true);
    one_side_timer_->setInterval(500);
    connect(one_side_timer_, &QTimer::timeout, this, &InspectWidget::show_loaded);
    connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
            [this] { on_load_refs(); });

    blink_timer_ = new QTimer(this);
    blink_timer_->setInterval(kBlinkIntervalDefaultMs);
    connect(blink_timer_, &QTimer::timeout, canvas_, &InspectCanvasWidget::toggle_blink);

    connect(browse_a, &QPushButton::clicked, this, &InspectWidget::on_browse_a);
    connect(browse_b, &QPushButton::clicked, this, &InspectWidget::on_browse_b);
    connect(load_btn, &QPushButton::clicked, this, &InspectWidget::on_load_refs);
    connect(mode_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
        const auto m = parse_mode(mode_combo_->currentData().toString().toStdString()).value_or(Mode::Side);
        canvas_->set_mode(m);
        sync_blink_timer();
        update_mode_controls();
    });
    connect(fit_btn, &QPushButton::clicked, canvas_, &InspectCanvasWidget::fit_to_viewport);
    connect(one_btn, &QPushButton::clicked, canvas_, &InspectCanvasWidget::zoom_actual);
    connect(swipe_slider_, &QSlider::valueChanged, this, [this](int v) {
        swipe_pct_label_->setText(QString("%1%").arg(v));
        canvas_->set_swipe_ratio(static_cast<double>(v) / 100.0);
    });
    connect(canvas_, &InspectCanvasWidget::swipe_ratio_changed, this, [this](double ratio) {
        const int pct = std::clamp(static_cast<int>(std::lround(ratio * 100.0)), 0, 100);
        const QSignalBlocker block(swipe_slider_);
        swipe_slider_->setValue(pct);
        swipe_pct_label_->setText(QString("%1%").arg(pct));
    });
    connect(blink_interval_spin_, qOverload<int>(&QSpinBox::valueChanged), this, [this](int ms) {
        blink_timer_->setInterval(clamp_blink_interval_ms(ms));
        sync_blink_timer();
    });
    connect(blink_auto_btn_, &QPushButton::toggled, this, [this](bool) {
        sync_blink_timer();
    });
    connect(blink_flip_btn_, &QPushButton::clicked, canvas_, &InspectCanvasWidget::toggle_blink);
    connect(diff_style_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
        const auto style =
            parse_diff_style(diff_style_combo_->currentData().toString().toStdString()).value_or(DiffStyle::Heatmap);
        canvas_->set_diff_style(style);
        update_mode_controls();
    });
    connect(gain_spin_, qOverload<int>(&QSpinBox::valueChanged), this, [this](int v) {
        canvas_->set_diff_gain(static_cast<double>(v));
    });
    connect(diff_underlay_check_, &QCheckBox::toggled, canvas_, &InspectCanvasWidget::set_diff_underlay);
    connect(edge_style_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, [this]() {
        const auto style =
            parse_edge_style(edge_style_combo_->currentData().toString().toStdString()).value_or(EdgeStyle::Overlay);
        canvas_->set_edge_style(style);
    });
    connect(canvas_, &InspectCanvasWidget::metrics_updated, metrics_label_, &QLabel::setText);
    connect(canvas_, &InspectCanvasWidget::pixel_probed, probe_label_, &QLabel::setText);
    connect(keep_btn, &QPushButton::clicked, this, [this]() { on_submit_verdict("keep"); });
    connect(maybe_btn, &QPushButton::clicked, this, [this]() { on_submit_verdict("maybe"); });
    connect(reject_btn, &QPushButton::clicked, this, [this]() { on_submit_verdict("reject"); });

    update_mode_controls();
}

void InspectWidget::sync_blink_timer() {
    const bool in_blink = canvas_->mode() == Mode::Blink;
    const bool auto_on = blink_auto_btn_ && blink_auto_btn_->isChecked();
    canvas_->set_blink_paused(!auto_on);
    if (in_blink && auto_on && screen_active_) {
        blink_timer_->setInterval(clamp_blink_interval_ms(blink_interval_spin_->value()));
        if (!blink_timer_->isActive()) blink_timer_->start();
    } else {
        if (blink_timer_->isActive()) blink_timer_->stop();
    }
}

void InspectWidget::update_mode_controls() {
    const Mode m = canvas_->mode();
    const bool is_swipe = (m == Mode::Swipe || m == Mode::Blend);
    swipe_label_->setText(m == Mode::Blend ? tr("B opacity") : tr("Swipe"));
    swipe_slider_->setAccessibleName(swipe_label_->text());
    const bool is_blink = (m == Mode::Blink);
    const bool is_diff = (m == Mode::Diff);
    const bool is_edges = (m == Mode::Edges);

    swipe_label_->setVisible(is_swipe);
    swipe_slider_->setVisible(is_swipe);
    swipe_pct_label_->setVisible(is_swipe);

    blink_interval_label_->setVisible(is_blink);
    blink_interval_spin_->setVisible(is_blink);
    blink_auto_btn_->setVisible(is_blink);
    blink_flip_btn_->setVisible(is_blink);

    diff_style_label_->setVisible(is_diff);
    diff_style_combo_->setVisible(is_diff);
    diff_gain_label_->setVisible(is_diff);
    gain_spin_->setVisible(is_diff);
    diff_underlay_check_->setVisible(is_diff && canvas_->diff_style() == DiffStyle::Heatmap);

    edge_style_label_->setVisible(is_edges);
    edge_style_combo_->setVisible(is_edges);
}

void InspectWidget::set_status(const QString& msg) {
    status_label_->setText(msg);
    emit status_message(msg);
}

void InspectWidget::load_local_pair(const QString& path_a, const QString& path_b) {
    a_edit_->setText(path_a);
    b_edit_->setText(path_b);
    ref_a_.reset();
    ref_b_.reset();
    const QString failure = QStringLiteral("Could not load one or both local images.");
    load_local(true, path_a, failure);
    load_local(false, path_b, failure);
}

void InspectWidget::load_images_direct(const QImage& a, const QImage& b,
                                       const std::optional<InspectRef>& ref_a,
                                       const std::optional<InspectRef>& ref_b) {
    drop_loads();
    status_strip_->settle();
    ref_a_ = ref_a;
    ref_b_ = ref_b;
    if (ref_a_) a_edit_->setText(QString::fromStdString(ref_text(*ref_a_)));
    if (ref_b_) b_edit_->setText(QString::fromStdString(ref_text(*ref_b_)));
    img_a_ = a;
    img_b_ = b;
    canvas_->set_images(img_a_, img_b_);
    a_on_canvas_ = !img_a_.isNull();
    b_on_canvas_ = !img_b_.isNull();
    worktree_a_ = worktree_b_ = worktree_;
}

void InspectWidget::apply_navigation_params(const std::optional<InspectRef>& a,
                                            const std::optional<InspectRef>& b,
                                            const std::string& worktree) {
    worktree_ = worktree;
    if (!a.has_value() && !b.has_value()) {
        // Local files have no ref: they may be on screen, still being read, or have failed.
        if (load_a_ || load_b_ || !img_a_.isNull() || !img_b_.isNull() || !error_a_.isEmpty() ||
            !error_b_.isEmpty()) return;
        status_strip_->set_empty(QStringLiteral("No comparison loaded"),
                                 QStringLiteral("Use Inspect from the Review or Gallery screen to "
                                                "open two images side by side here."));
        return;
    }
    if (a.has_value()) {
        ref_a_ = a;
        a_edit_->setText(QString::fromStdString(ref_text(*a)));
        fetch_ref(true, *a, worktree);
    }
    if (b.has_value()) {
        ref_b_ = b;
        b_edit_->setText(QString::fromStdString(ref_text(*b)));
        fetch_ref(false, *b, worktree);
    }
}

void InspectWidget::reload_current() {
    const std::string last = worktree_, of_a = worktree_a_, of_b = worktree_b_;
    if (ref_a_ || !ref_b_) apply_navigation_params(ref_a_, std::nullopt, of_a);
    if (ref_b_) apply_navigation_params(std::nullopt, ref_b_, of_b);
    worktree_ = last;
}

void InspectWidget::set_mode(Mode mode) {
    canvas_->set_mode(mode);
    if (int idx = mode_combo_->findData(QString::fromStdString(mode_id(mode))); idx >= 0) {
        const QSignalBlocker block(mode_combo_);
        mode_combo_->setCurrentIndex(idx);
    }
    sync_blink_timer();
    update_mode_controls();
}

void InspectWidget::set_blink_interval_ms(int ms) {
    blink_interval_spin_->setValue(clamp_blink_interval_ms(ms));
}

void InspectWidget::set_blink_auto(bool enabled) {
    blink_auto_btn_->setChecked(enabled);
}

void InspectWidget::set_diff_style(DiffStyle style) {
    if (int idx = diff_style_combo_->findData(QString::fromStdString(diff_style_id(style))); idx >= 0) {
        diff_style_combo_->setCurrentIndex(idx);
    }
}

void InspectWidget::set_diff_gain(int gain) {
    gain_spin_->setValue(std::clamp(gain, 1, 16));
}

void InspectWidget::set_diff_underlay(bool enabled) {
    diff_underlay_check_->setChecked(enabled);
}

void InspectWidget::set_edge_style(EdgeStyle style) {
    if (int idx = edge_style_combo_->findData(QString::fromStdString(edge_style_id(style))); idx >= 0) {
        edge_style_combo_->setCurrentIndex(idx);
    }
}

void InspectWidget::pause_for_deactivation() {
    screen_active_ = false;
    sync_blink_timer();
}

void InspectWidget::resume_for_activation() {
    screen_active_ = true;
    sync_blink_timer();
}

int InspectWidget::blink_interval_ms() const {
    return blink_interval_spin_ ? blink_interval_spin_->value() : kBlinkIntervalDefaultMs;
}

bool InspectWidget::blink_timer_active() const {
    return blink_timer_ && blink_timer_->isActive();
}

InspectScreen::InspectScreen(QWidget* parent) : parent_(parent) {}

rp::dashboard::ScreenDescriptor InspectScreen::descriptor() const {
    return {
        "inspect",
        "Inspect",
        "Art Review",
        "Compare two images: side-by-side, swipe, blink, difference heatmap, edges, and metrics",
    };
}

QWidget* InspectScreen::widget() {
    if (!widget_) widget_ = new InspectWidget(parent_);
    return widget_;
}

void InspectScreen::attach(const rp::dashboard::ScreenContext& ctx) {
    ctx_ = ctx;
    if (!widget_) widget_ = new InspectWidget(parent_);
    widget_->set_api_client(ctx_.api);
    QObject::connect(widget_, &InspectWidget::status_message, widget_, [this](const QString& msg) {
        if (ctx_.set_status) ctx_.set_status(msg.toStdString());
    });
}

void InspectScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
    if (!widget_) return;
    widget_->resume_for_activation();
    std::string raw_a;
    std::string raw_b;
    std::string wt;
    if (auto it = request.params.find("a"); it != request.params.end()) raw_a = it->second;
    if (auto it = request.params.find("b"); it != request.params.end()) raw_b = it->second;
    if (auto it = request.params.find("worktree"); it != request.params.end()) wt = it->second;

    const std::optional<InspectRef> ra = raw_a.empty() ? std::nullopt : parse_ref(raw_a);
    const std::optional<InspectRef> rb = raw_b.empty() ? std::nullopt : parse_ref(raw_b);
    if (ra.has_value() || rb.has_value()) {
        widget_->apply_navigation_params(ra, rb, wt);
    } else if (!raw_a.empty() || !raw_b.empty()) {
        widget_->load_local_pair(QString::fromStdString(raw_a), QString::fromStdString(raw_b));
    } else {
        widget_->reload_current();
    }
}

void InspectScreen::on_deactivated() {
    if (widget_) widget_->pause_for_deactivation();
}

}  // namespace rp::dashboard::inspect
