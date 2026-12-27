#include "image_cutter_panel.hpp"

#include "screens/extract/options/options_model.hpp"
#include "ui/theme/theme_metrics.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QFileDialog>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QLabel>
#include <QLineEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QResizeEvent>
#include <QScrollArea>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>
#include <filesystem>
#include <utility>

namespace rp::dashboard::extract {

// ---------------------------------------------------------------------------
// ImageCutterPanel
// ---------------------------------------------------------------------------

ImageCutterPanel::ImageCutterPanel(QWidget* parent) : QWidget(parent) {
    auto* root = new QVBoxLayout(this);
    ui::theme_gaps(this, root, "space_sm", {"space_sm"});

    // Top bar: source image + output dir + Cut / Cancel
    auto* top = new QHBoxLayout();
    auto* open_btn = new QPushButton("Open Sheet Image…", this);
    source_edit_ = new QLineEdit(this);
    source_edit_->setPlaceholderText("Path to strip or grid sheet image (.png, .jpg, .webp)…");
    auto* load_btn = new QPushButton("Load", this);
    top->addWidget(open_btn);
    top->addWidget(source_edit_, 1);
    top->addWidget(load_btn);
    root->addLayout(top);

    auto* splitter = new QSplitter(Qt::Horizontal, this);

    // Left controls pane
    auto* left_box = new QGroupBox("Sheet Cut Settings", splitter);
    auto* left_v = new QVBoxLayout(left_box);
    auto* form = new QFormLayout();

    arrangement_combo_ = new QComboBox(left_box);
    arrangement_combo_->addItem("Grid (Row-major)", static_cast<int>(SheetArrangement::Grid));
    arrangement_combo_->addItem("Vertical Strip", static_cast<int>(SheetArrangement::Vertical));
    arrangement_combo_->addItem("Horizontal Strip", static_cast<int>(SheetArrangement::Horizontal));
    arrangement_combo_->addItem("Auto Panels (Comic/Manga)", static_cast<int>(SheetArrangement::AutoPanels));
    form->addRow("Arrangement", arrangement_combo_);

    reading_order_combo_ = new QComboBox(left_box);
    reading_order_combo_->setObjectName("imageCutterReadingOrder");
    reading_order_combo_->addItem("LTR (Left → Right)", QStringLiteral("ltr"));
    reading_order_combo_->addItem("RTL (Right → Left)", QStringLiteral("rtl"));
    form->addRow("Reading order", reading_order_combo_);
    find_again_btn_ = new QPushButton("Find Panels Again", left_box);
    find_again_btn_->setToolTip("Search this page afresh and drop the corners you moved on it. An earlier export "
                                "keeps its corners until the page is cut or exported again.");
    form->addRow("", find_again_btn_);

    auto make_spin = [&](int lo, int hi, int val) {
        auto* sp = new QSpinBox(left_box);
        sp->setRange(lo, hi);
        sp->setValue(val);
        sp->setSuffix(" px");
        return sp;
    };

    frame_w_spin_ = make_spin(1, 16384, 256);
    frame_h_spin_ = make_spin(1, 16384, 256);
    offset_x_spin_ = make_spin(0, 16384, 0);
    offset_y_spin_ = make_spin(0, 16384, 0);
    spacing_x_spin_ = make_spin(0, 4096, 0);
    spacing_y_spin_ = make_spin(0, 4096, 0);
    partial_check_ = new QCheckBox("Include partial edge frames", left_box);

    form->addRow("Frame width", frame_w_spin_);
    form->addRow("Frame height", frame_h_spin_);
    form->addRow("Offset X", offset_x_spin_);
    form->addRow("Offset Y", offset_y_spin_);
    form->addRow("Spacing X", spacing_x_spin_);
    form->addRow("Spacing Y", spacing_y_spin_);
    form->addRow("", partial_check_);

    auto* out_row = new QHBoxLayout();
    out_dir_edit_ = new QLineEdit(left_box);
    out_dir_edit_->setPlaceholderText("Default: $ROGUE_PLAY_DATA/extract/<stem>_sheet");
    auto* out_browse = new QPushButton("Browse…", left_box);
    out_row->addWidget(out_dir_edit_, 1);
    out_row->addWidget(out_browse);
    form->addRow("Output folder", out_row);

    left_v->addLayout(form);

    summary_label_ = new QLabel("No image loaded.", left_box);
    summary_label_->setWordWrap(true);
    left_v->addWidget(summary_label_);

    auto* run_row = new QHBoxLayout();
    cut_btn_ = new QPushButton("Cut Frames", left_box);
    batch_btn_ = new QPushButton("Batch Folder…", left_box);
    batch_btn_->setObjectName("imageCutterBatchFolder");
    cancel_btn_ = new QPushButton("Cancel", left_box);
    cancel_btn_->setEnabled(false);
    run_row->addWidget(cut_btn_, 1);
    run_row->addWidget(batch_btn_);
    run_row->addWidget(cancel_btn_);
    left_v->addLayout(run_row);

    progress_bar_ = new QProgressBar(left_box);
    progress_bar_->setRange(0, 100);
    progress_bar_->setValue(0);
    left_v->addWidget(progress_bar_);
    left_v->addStretch(1);

    splitter->addWidget(left_box);

    // Right overlay canvas + zoom toolbar
    auto* right_w = new QWidget(splitter);
    auto* right_v = new QVBoxLayout(right_w);
    right_v->setContentsMargins(0, 0, 0, 0);

    auto* zoom_bar = new QHBoxLayout();
    auto* fit_btn = new QPushButton("Fit", right_w);
    auto* one_btn = new QPushButton("1:1", right_w);
    auto* zout_btn = new QPushButton("Zoom -", right_w);
    auto* zin_btn = new QPushButton("Zoom +", right_w);
    zoom_label_ = new QLabel("Fit", right_w);
    zoom_bar->addWidget(fit_btn);
    zoom_bar->addWidget(one_btn);
    zoom_bar->addWidget(zout_btn);
    zoom_bar->addWidget(zin_btn);
    zoom_bar->addStretch(1);
    zoom_bar->addWidget(zoom_label_);
    right_v->addLayout(zoom_bar);

    scroll_area_ = new QScrollArea(right_w);
    scroll_area_->setWidgetResizable(false);
    canvas_ = new SheetOverlayCanvas(scroll_area_);
    scroll_area_->setWidget(canvas_);
    right_v->addWidget(scroll_area_, 1);

    splitter->addWidget(right_w);
    splitter->setStretchFactor(0, 3);
    splitter->setStretchFactor(1, 7);
    root->addWidget(splitter, 1);

    connect(open_btn, &QPushButton::clicked, this, &ImageCutterPanel::on_browse_image);
    connect(load_btn, &QPushButton::clicked, this, [this]() { load_image_file(source_edit_->text()); });
    connect(source_edit_, &QLineEdit::returnPressed, this, [this]() { load_image_file(source_edit_->text()); });
    connect(out_browse, &QPushButton::clicked, this, &ImageCutterPanel::on_browse_out_dir);
    connect(out_dir_edit_, &QLineEdit::textChanged, this, &ImageCutterPanel::on_params_changed);

    connect(arrangement_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &ImageCutterPanel::on_params_changed);
    connect(reading_order_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &ImageCutterPanel::on_params_changed);
    connect(find_again_btn_, &QPushButton::clicked, this, &ImageCutterPanel::find_panels_again);
    connect(batch_btn_, &QPushButton::clicked, this, &ImageCutterPanel::on_batch_folder_clicked);
    connect(canvas_, &SheetOverlayCanvas::panel_vertex_moved, this, &ImageCutterPanel::apply_panel_vertex_edit);
    connect(frame_w_spin_, qOverload<int>(&QSpinBox::valueChanged), this, &ImageCutterPanel::on_params_changed);
    connect(frame_h_spin_, qOverload<int>(&QSpinBox::valueChanged), this, &ImageCutterPanel::on_params_changed);
    connect(offset_x_spin_, qOverload<int>(&QSpinBox::valueChanged), this, &ImageCutterPanel::on_params_changed);
    connect(offset_y_spin_, qOverload<int>(&QSpinBox::valueChanged), this, &ImageCutterPanel::on_params_changed);
    connect(spacing_x_spin_, qOverload<int>(&QSpinBox::valueChanged), this, &ImageCutterPanel::on_params_changed);
    connect(spacing_y_spin_, qOverload<int>(&QSpinBox::valueChanged), this, &ImageCutterPanel::on_params_changed);
    connect(partial_check_, &QCheckBox::toggled, this, &ImageCutterPanel::on_params_changed);

    connect(fit_btn, &QPushButton::clicked, this, [this]() {
        canvas_->set_fit_mode(true, scroll_area_->viewport()->size());
        zoom_label_->setText("Fit");
    });
    connect(one_btn, &QPushButton::clicked, this, [this]() {
        canvas_->set_zoom(1.0);
        zoom_label_->setText("100%");
    });
    connect(zout_btn, &QPushButton::clicked, this, [this]() {
        canvas_->set_zoom(canvas_->zoom() / 1.25);
        zoom_label_->setText(QString("%1%").arg(static_cast<int>(canvas_->zoom() * 100.0)));
    });
    connect(zin_btn, &QPushButton::clicked, this, [this]() {
        canvas_->set_zoom(canvas_->zoom() * 1.25);
        zoom_label_->setText(QString("%1%").arg(static_cast<int>(canvas_->zoom() * 100.0)));
    });

    connect(cut_btn_, &QPushButton::clicked, this, &ImageCutterPanel::start_cut_now);
    connect(cancel_btn_, &QPushButton::clicked, this, &ImageCutterPanel::cancel_cut);

    refresh_overlay();
}

ImageCutterConfig ImageCutterPanel::config() const {
    return config_;
}

void ImageCutterPanel::set_config(const ImageCutterConfig& raw_cfg) {
    ImageCutterConfig cfg = raw_cfg;
    cfg.sanitize();
    config_ = cfg;

    updating_ui_ = true;
    source_edit_->setText(QString::fromStdString(cfg.source_path));
    out_dir_edit_->setText(QString::fromStdString(cfg.out_dir));
    const int idx = arrangement_combo_->findData(static_cast<int>(cfg.arrangement));
    if (idx >= 0) arrangement_combo_->setCurrentIndex(idx);
    if (reading_order_combo_) {
        const int ridx = reading_order_combo_->findData(QString::fromStdString(cfg.reading_order));
        if (ridx >= 0) reading_order_combo_->setCurrentIndex(ridx);
    }
    frame_w_spin_->setValue(cfg.frame_w);
    frame_h_spin_->setValue(cfg.frame_h);
    offset_x_spin_->setValue(cfg.offset_x);
    offset_y_spin_->setValue(cfg.offset_y);
    spacing_x_spin_->setValue(cfg.spacing_x);
    spacing_y_spin_->setValue(cfg.spacing_y);
    partial_check_->setChecked(cfg.include_partial);
    updating_ui_ = false;

    // The old image does not belong to the new settings.
    load_job_.cancel();
    source_image_ = {};
    canvas_->set_image({});
    summary_label_->setText("No image loaded.");
    refresh_overlay();
    load_image_file(QString::fromStdString(cfg.source_path));
}

void ImageCutterPanel::resizeEvent(QResizeEvent* event) {
    QWidget::resizeEvent(event);
    if (canvas_ && canvas_->fit_mode()) {
        canvas_->set_fit_mode(true, scroll_area_->viewport()->size());
    }
}

void ImageCutterPanel::on_browse_image() {
    const QString file = QFileDialog::getOpenFileName(
        this, "Open Strip / Grid Sheet Image", source_edit_->text(),
        "Images (*.png *.jpg *.jpeg *.bmp *.webp);;All Files (*)");
    if (!file.isEmpty()) load_image_file(file);
}

void ImageCutterPanel::on_browse_out_dir() {
    const QString dir = QFileDialog::getExistingDirectory(
        this, "Select Output Folder for Cut Frames", out_dir_edit_->text());
    if (!dir.isEmpty()) out_dir_edit_->setText(dir);
}

void ImageCutterPanel::on_params_changed() {
    if (updating_ui_) return;
    const std::string out_dir = std::exchange(config_.out_dir, out_dir_edit_->text().trimmed().toStdString());
    config_.arrangement =
        static_cast<SheetArrangement>(arrangement_combo_->currentData().toInt());
    if (reading_order_combo_) {
        config_.reading_order = reading_order_combo_->currentData().toString().toStdString();
    }
    config_.frame_w = frame_w_spin_->value();
    config_.frame_h = frame_h_spin_->value();
    config_.offset_x = offset_x_spin_->value();
    config_.offset_y = offset_y_spin_->value();
    config_.spacing_x = spacing_x_spin_->value();
    config_.spacing_y = spacing_y_spin_->value();
    config_.include_partial = partial_check_->isChecked();
    config_.sanitize();
    refresh_overlay();
    if (config_.out_dir != out_dir) look_up_recorded_panels();
    emit config_changed();
}

std::string ImageCutterPanel::resolve_target_out_dir() const {
    if (!config_.out_dir.empty()) return config_.out_dir;
    const std::string stem = stem_from_path(config_.source_path);
    const std::string base = default_out_root_.empty() ? "extract" : default_out_root_;
    return (std::filesystem::path(base) / ((stem.empty() ? "sheet" : stem) + "_sheet")).string();
}

}  // namespace rp::dashboard::extract
