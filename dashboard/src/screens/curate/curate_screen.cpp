#include "curate_screen.hpp"
#include "ui/data/art_selection.hpp"

#include <QBuffer>
#include <QCheckBox>
#include <QComboBox>
#include <QFile>
#include <QFileDialog>
#include <QFileInfo>
#include <QFormLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QScrollBar>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QTextEdit>
#include <QVBoxLayout>

#include <algorithm>

#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::curate {

CurateWidget::CurateWidget(QWidget* parent) : QWidget(parent) {
    build_ui();
}

void CurateWidget::build_ui() {
    auto* root = new QVBoxLayout(this);
    ui::theme_gaps(this, root, nullptr, {"space_md"});

    tabs_ = new QTabWidget(this);

    // =========================================================================
    // Tab 1: Art Sets (/sets)
    // =========================================================================
    auto* sets_page = new QWidget(tabs_);
    auto* sets_root = new QVBoxLayout(sets_page);

    auto* create_row = new QHBoxLayout();
    new_set_name_ = new QLineEdit(sets_page);
    new_set_name_->setPlaceholderText("New art set name…");
    auto* create_btn = new QPushButton("Create Set", sets_page);
    create_btn->setObjectName("curateCreateSet");
    auto* refresh_sets_btn = new QPushButton("Refresh", sets_page);
    create_row->addWidget(new_set_name_, 1);
    create_row->addWidget(create_btn);
    create_row->addWidget(refresh_sets_btn);
    sets_root->addLayout(create_row);

    auto* splitter = new QSplitter(Qt::Horizontal, sets_page);

    // Left: Sets list
    auto* left_box = new QGroupBox("Art Sets", splitter);
    auto* left_layout = new QVBoxLayout(left_box);
    sets_list_ = new QListWidget(left_box);
    left_layout->addWidget(sets_list_, 1);
    splitter->addWidget(left_box);

    // Middle: Images in selected set
    auto* mid_box = new QGroupBox("Set Images", splitter);
    auto* mid_layout = new QVBoxLayout(mid_box);
    auto* filter_row = new QHBoxLayout();
    bucket_filter_combo_ = new QComboBox(mid_box);
    bucket_filter_combo_->addItem("All", "all");
    bucket_filter_combo_->addItem("Inbox", "inbox");
    bucket_filter_combo_->addItem("Kept", "kept");
    bucket_filter_combo_->addItem("Rejected", "rejected");
    auto* upload_btn = new QPushButton("Upload PNG…", mid_box);
    upload_btn->setObjectName("curateUpload");
    filter_row->addWidget(new QLabel("Bucket:", mid_box));
    filter_row->addWidget(bucket_filter_combo_);
    filter_row->addWidget(upload_btn);
    mid_layout->addLayout(filter_row);

    images_list_ = new QListWidget(mid_box);
    mid_layout->addWidget(images_list_, 1);
    auto* edit = new QPushButton(tr("Edit image…"), mid_box);
    edit->setObjectName("editSetImage");
    mid_layout->addWidget(edit);
    connect(edit, &QPushButton::clicked, this, [this] {
        auto image = selected_image();
        if (!navigate_ || !image || !current_set_) {
            set_status(tr("Select an image first."));
            return;
        }
        ++sets_epoch_;
        ++detail_epoch_;
        open_set_ = current_set_->id;  // coming back returns to this image's set
        navigate_(ArtSelection{current_set_->id, image->name, bucket_id(image->bucket),
                               image->sha256}.route("editor"));
    });

    auto* diag_row = new QHBoxLayout();
    auto* warn_btn = new QPushButton("Warnings", mid_box);
    auto* div_btn = new QPushButton("Diversity", mid_box);
    promote_adult_check_ = new QCheckBox("Adult confirmed", mid_box);
    auto* promote_btn = new QPushButton("Promote Kept", mid_box);
    promote_btn->setObjectName("curatePromoteKept");
    diag_row->addWidget(warn_btn);
    diag_row->addWidget(div_btn);
    diag_row->addWidget(promote_adult_check_);
    diag_row->addWidget(promote_btn);
    mid_layout->addLayout(diag_row);

    analysis_label_ = new QLabel(mid_box);
    analysis_label_->setWordWrap(true);
    mid_layout->addWidget(analysis_label_);
    splitter->addWidget(mid_box);

    // Right: Image preview + Caption/Tags/Rating/Bucket editor
    auto* right_box = new QGroupBox("Inspector", splitter);
    auto* right_layout = new QVBoxLayout(right_box);
    preview_label_ = new QLabel("Select an image", right_box);
    preview_label_->setMinimumSize(220, 220);
    preview_label_->setAlignment(Qt::AlignCenter);
    right_layout->addWidget(preview_label_);

    image_meta_label_ = new QLabel(right_box);
    image_meta_label_->setWordWrap(true);
    right_layout->addWidget(image_meta_label_);

    auto* ed_form = new QFormLayout();
    caption_edit_ = new QTextEdit(right_box);
    caption_edit_->setMaximumHeight(80);
    auto* save_cap_btn = new QPushButton("Save Caption", right_box);
    save_cap_btn->setObjectName("curateSaveCaption");
    ed_form->addRow("Caption", caption_edit_);
    ed_form->addRow("", save_cap_btn);

    auto* tags_row = new QHBoxLayout();
    tags_edit_ = new QLineEdit(right_box);
    tags_edit_->setPlaceholderText("comma, separated, tags");
    auto* save_tags_btn = new QPushButton("Save Tags", right_box);
    save_tags_btn->setObjectName("curateSaveTags");
    tags_row->addWidget(tags_edit_, 1);
    tags_row->addWidget(save_tags_btn);
    ed_form->addRow("Tags", tags_row);

    auto* rate_row = new QHBoxLayout();
    rating_spin_ = new QSpinBox(right_box);
    rating_spin_->setRange(1, 5);
    rating_spin_->setValue(3);
    auto* save_rate_btn = new QPushButton("Save Rating", right_box);
    save_rate_btn->setObjectName("curateSaveRating");
    rate_row->addWidget(rating_spin_);
    rate_row->addWidget(save_rate_btn);
    ed_form->addRow("Overseer Rating", rate_row);
    right_layout->addLayout(ed_form);

    auto* move_row = new QHBoxLayout();
    auto* to_inbox_btn = new QPushButton("-> Inbox", right_box);
    to_inbox_btn->setObjectName("curateToInbox");
    auto* to_kept_btn = new QPushButton("-> Kept", right_box);
    to_kept_btn->setObjectName("curateToKept");
    auto* to_rej_btn = new QPushButton("-> Rejected", right_box);
    to_rej_btn->setObjectName("curateToRejected");
    move_row->addWidget(to_inbox_btn);
    move_row->addWidget(to_kept_btn);
    move_row->addWidget(to_rej_btn);
    right_layout->addLayout(move_row);
    right_layout->addWidget(build_set_aside_box(right_box));
    right_layout->addStretch(1);
    splitter->addWidget(right_box);

    splitter->setStretchFactor(0, 2);
    splitter->setStretchFactor(1, 3);
    splitter->setStretchFactor(2, 4);
    sets_root->addWidget(splitter, 1);

    status_label_ = new QLabel(sets_page);
    status_label_->setWordWrap(true);
    sets_root->addWidget(status_label_);
    status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
    sets_root->insertWidget(sets_root->indexOf(status_label_), status_strip_);
    connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
            [this] { refresh_all(); });

    tabs_->addTab(sets_page, "Art Sets");

    // =========================================================================
    // Tab 2: Catalog Curate (/catalog/images, /catalog/datasets)
    // =========================================================================
    auto* cat_page = new QWidget(tabs_);
    auto* cat_root = new QVBoxLayout(cat_page);

    auto* cat_top = new QHBoxLayout();
    role_label_ = new QLabel("Role: partner (read-only adult gate)", cat_page);
    catalog_state_combo_ = new QComboBox(cat_page);
    catalog_state_combo_->addItem("All states", "");
    catalog_state_combo_->addItem("inbox", "inbox");
    catalog_state_combo_->addItem("kept", "kept");
    catalog_state_combo_->addItem("rejected", "rejected");
    catalog_state_combo_->addItem("flagged", "flagged");
    auto* cat_refresh_btn = new QPushButton("Refresh Catalog", cat_page);
    cat_top->addWidget(role_label_);
    cat_top->addWidget(catalog_state_combo_);
    cat_top->addWidget(cat_refresh_btn);
    cat_top->addStretch(1);
    cat_root->addLayout(cat_top);

    catalog_table_ = new QTableWidget(0, 6, cat_page);
    catalog_table_->setHorizontalHeaderLabels(
        {"ID", "Review State", "Tier", "Source", "Aesthetic v3", "Age Signal"});
    catalog_table_->setSelectionBehavior(QAbstractItemView::SelectRows);
    catalog_table_->setSelectionMode(QAbstractItemView::ExtendedSelection);
    catalog_table_->horizontalHeader()->setSectionResizeMode(QHeaderView::ResizeToContents);
    catalog_table_->horizontalHeader()->setStretchLastSection(true);
    cat_root->addWidget(catalog_table_, 1);

    auto* cat_actions = new QHBoxLayout();
    auto* adult_ok_btn = new QPushButton("Approve Adult Review", cat_page);
    adult_ok_btn->setObjectName("curateApproveAdult");
    auto* adult_rej_btn = new QPushButton("Reject Adult Review", cat_page);
    adult_rej_btn->setObjectName("curateRejectAdult");
    cat_actions->addWidget(adult_ok_btn);
    cat_actions->addWidget(adult_rej_btn);
    cat_actions->addStretch(1);
    cat_root->addLayout(cat_actions);

    auto* exp_box = new QGroupBox("Export Catalog Dataset", cat_page);
    auto* exp_form = new QFormLayout(exp_box);
    export_name_edit_ = new QLineEdit(exp_box);
    export_name_edit_->setPlaceholderText("Optional dataset name");
    trigger_edit_ = new QLineEdit(exp_box);
    trigger_edit_->setPlaceholderText("character_slug");
    trigger_preview_label_ = new QLabel(QString::fromStdString(trigger_preview("")), exp_box);
    purpose_combo_ = new QComboBox(exp_box);
    purpose_combo_->addItem("character_lora");
    purpose_combo_->addItem("style_lora");
    purpose_combo_->addItem("eval");
    export_adult_check_ = new QCheckBox("Overseer confirmed all T1/T2 subjects are adult-coded", exp_box);
    auto* export_btn = new QPushButton("Export Selected to Dataset", exp_box);
    export_btn->setObjectName("curateExport");
    exp_form->addRow("Dataset name", export_name_edit_);
    exp_form->addRow("Trigger base", trigger_edit_);
    exp_form->addRow("Trigger preview", trigger_preview_label_);
    exp_form->addRow("Purpose", purpose_combo_);
    exp_form->addRow("", export_adult_check_);
    auto* export_row = new QHBoxLayout();  // keeps the button as wide as its text, not the form
    export_row->addWidget(export_btn);
    export_row->addStretch(1);
    exp_form->addRow("", export_row);
    cat_root->addWidget(exp_box);

    catalog_status_label_ = new QLabel(cat_page);
    catalog_status_label_->setWordWrap(true);
    cat_root->addWidget(catalog_status_label_);

    tabs_->addTab(cat_page, "Catalog Curate");
    root->addWidget(tabs_, 1);

    // Signals
    connect(create_btn, &QPushButton::clicked, this, &CurateWidget::on_create_set);
    connect(refresh_sets_btn, &QPushButton::clicked, this, &CurateWidget::refresh_all);
    connect(sets_list_, &QListWidget::currentRowChanged, this, &CurateWidget::on_set_selected);
    connect(bucket_filter_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &CurateWidget::rebuild_images_list);
    connect(upload_btn, &QPushButton::clicked, this, &CurateWidget::on_upload_png);
    connect(images_list_, &QListWidget::currentRowChanged, this, &CurateWidget::on_image_selected);
    connect(save_cap_btn, &QPushButton::clicked, this, &CurateWidget::on_save_caption);
    connect(save_tags_btn, &QPushButton::clicked, this, &CurateWidget::on_save_tags);
    connect(save_rate_btn, &QPushButton::clicked, this, &CurateWidget::on_save_rating);
    connect(to_inbox_btn, &QPushButton::clicked, this, [this]() { on_move_bucket(0); });
    connect(to_kept_btn, &QPushButton::clicked, this, [this]() { on_move_bucket(1); });
    connect(to_rej_btn, &QPushButton::clicked, this, [this]() { on_move_bucket(2); });
    connect(warn_btn, &QPushButton::clicked, this, &CurateWidget::on_check_warnings);
    connect(div_btn, &QPushButton::clicked, this, &CurateWidget::on_check_diversity);
    connect(promote_btn, &QPushButton::clicked, this, &CurateWidget::on_promote_set);

    connect(cat_refresh_btn, &QPushButton::clicked, this, &CurateWidget::on_refresh_catalog);
    connect(catalog_state_combo_, qOverload<int>(&QComboBox::currentIndexChanged), this, &CurateWidget::on_refresh_catalog);
    connect(adult_ok_btn, &QPushButton::clicked, this, [this]() { on_adult_review("passed"); });
    connect(adult_rej_btn, &QPushButton::clicked, this, [this]() { on_adult_review("failed"); });
    connect(trigger_edit_, &QLineEdit::textChanged, this, [this](const QString& t) {
        trigger_preview_label_->setText(QString::fromStdString(trigger_preview(t.toStdString())));
    });
    connect(export_btn, &QPushButton::clicked, this, &CurateWidget::on_export_dataset);
}

void CurateWidget::set_status(const QString& msg) {
    status_label_->setText(msg);
    emit status_message(msg);
}

void CurateWidget::get_raw(const std::string& path,
                           std::function<void(bool, const QByteArray&, const QString&)> cb) {
    api_.get_bytes(QString::fromStdString(path), [cb = std::move(cb)](const rp::dashboard::ApiResponse& r) {
        cb(r.ok, r.raw_body, r.error);
    });
}

void CurateWidget::post_json_str(const std::string& path, const std::string& json_body,
                                 std::function<void(bool, const std::string&, const QString&)> cb) {
    api_.post(QString::fromStdString(path), QByteArray::fromStdString(json_body),
              [cb = std::move(cb)](const rp::dashboard::ApiResponse& r) {
                  cb(r.ok, r.raw_body.toStdString(), r.error);
              });
}

void CurateWidget::refresh_all() {
    status_strip_->set_loading(QStringLiteral("Loading art sets…"));
    get_raw(sets_url(), [this, epoch = ++sets_epoch_](bool ok, const QByteArray& bytes, const QString& err) {
        if (epoch != sets_epoch_) return;
        if (!ok) {
            status_strip_->set_error(QStringLiteral("Failed to load sets: %1").arg(err));
            set_status("Failed to load sets: " + err);
            return;
        }
        // An unreadable reply says nothing about which sets exist, so nothing may be dropped for it.
        if (!QJsonDocument::fromJson(bytes)["sets"].isArray()) {
            status_strip_->set_error(tr("The list of art sets could not be read."));
            set_status(tr("The list of art sets could not be read."));
            return;
        }
        apply_sets_json(bytes.toStdString());
        status_strip_->settle();
        set_status(QString("Loaded %1 art set(s).").arg(sets_.size()));
        if (sets_.empty()) {
            status_strip_->set_empty(QStringLiteral("No art sets yet"),
                                     QStringLiteral("Create a set to organise and caption images."));
        }
    });
    get_raw("/health", [this](bool ok, const QByteArray& bytes, const QString&) {
        role_ = ok ? dashboard_role_from_json(bytes.toStdString()) : DashboardRole::Partner;
        role_label_->setText(role_ == DashboardRole::Overseer ? "Role: overseer"
                                                             : "Role: partner (read-only adult gate)");
    });
    on_refresh_catalog();
}

void CurateWidget::apply_sets_json(const std::string& body) {
    sets_ = sets_from_json(body);
    drop_missing_sets();
    rebuild_sets_list();
}

void CurateWidget::apply_art_set_json(const std::string& body) {
    current_set_ = art_set_from_json(body);
    open_set_ = current_set_->id;
    rebuild_images_list();
}

void CurateWidget::apply_warnings_json(const std::string& body) {
    warnings_ = warnings_from_json(body);
    if (warnings_.empty()) {
        analysis_label_->setText("Warnings: none");
    } else {
        QStringList lines;
        for (const auto& w : warnings_) {
            lines << QString("[%1] %2: %3")
                         .arg(QString::fromStdString(w.code),
                              QString::fromStdString(w.image),
                              QString::fromStdString(w.message));
        }
        analysis_label_->setText(lines.join("\n"));
    }
}

void CurateWidget::apply_diversity_json(const std::string& body) {
    diversity_ = diversity_from_json(body);
    analysis_label_->setText(QString::fromStdString(diversity_summary(*diversity_)));
}

void CurateWidget::apply_catalog_images_json(const std::string& body) {
    catalog_images_ = catalog_images_from_json(body);
    rebuild_catalog_table();
}

void CurateWidget::rebuild_sets_list() {
    const int scroll = sets_list_->verticalScrollBar()->value();
    sets_list_->blockSignals(true);
    sets_list_->clear();
    int restore_row = -1;
    for (size_t i = 0; i < sets_.size(); ++i) {
        const auto& s = sets_[i];
        const auto counts = sorted_counts(s.counts);
        QStringList badges;
        for (const auto& [b, n] : counts) {
            badges << QString("%1:%2").arg(QString::fromStdString(bucket_id(b)), QString::number(n));
        }
        auto* item = new QListWidgetItem(
            QString("%1 (%2)").arg(QString::fromStdString(s.name), badges.join(" ")), sets_list_);
        item->setData(Qt::UserRole, QString::fromStdString(s.id));
        if (s.id == open_set_) restore_row = static_cast<int>(i);
    }
    sets_list_->blockSignals(false);
    if (restore_row >= 0) {
        sets_list_->setAutoScroll(false);
        sets_list_->setCurrentRow(restore_row);
        sets_list_->setAutoScroll(true);
        sets_list_->doItemsLayout();
        sets_list_->verticalScrollBar()->setValue(scroll);
    } else if (!sets_.empty()) sets_list_->setCurrentRow(0);
}

void CurateWidget::rebuild_catalog_table() {
    catalog_table_->setRowCount(static_cast<int>(catalog_images_.size()));
    for (size_t i = 0; i < catalog_images_.size(); ++i) {
        const auto& c = catalog_images_[i];
        const int r = static_cast<int>(i);
        catalog_table_->setItem(r, 0, new QTableWidgetItem(QString::fromStdString(c.id)));
        catalog_table_->setItem(r, 1, new QTableWidgetItem(QString::fromStdString(c.review_state)));
        catalog_table_->setItem(r, 2, new QTableWidgetItem(QString::fromStdString(c.content_tier.value_or("—"))));
        catalog_table_->setItem(r, 3, new QTableWidgetItem(QString::fromStdString(c.source_site.value_or("—"))));
        catalog_table_->setItem(
            r, 4,
            new QTableWidgetItem(c.aesthetic_waifu_v3.has_value()
                                     ? QString::number(*c.aesthetic_waifu_v3, 'f', 2)
                                     : "—"));
        catalog_table_->setItem(r, 5, new QTableWidgetItem(QString::fromStdString(c.age_signal.value_or("—"))));
    }
}

// After a write to a set: shows the result, unless another set was opened meanwhile.
void CurateWidget::reload_if_open(const std::string& set_id) {
    if (set_id == open_set_) load_set_detail(set_id);
}

void CurateWidget::load_set_detail(const std::string& set_id) {
    open_set_ = set_id;
    get_raw(set_url(set_id), [this, set_id, epoch = ++detail_epoch_](bool ok, const QByteArray& bytes, const QString& err) {
        if (epoch != detail_epoch_) return;
        const std::string body = bytes.toStdString();
        if (!ok || art_set_from_json(body).id != set_id) {
            set_status("Failed to load set detail: " + (ok ? tr("the reply is not this set") : err));
            // The set before it is still on screen. Selecting it again also reloads it, because
            // it may have changed while this one was asked for.
            const bool listed = current_set_ && current_set_->id != set_id &&
                std::any_of(sets_.begin(), sets_.end(), [&](const SetSummary& s) { return s.id == current_set_->id; });
            if (current_set_) open_set_ = current_set_->id;
            if (listed) rebuild_sets_list();
            return;
        }
        apply_art_set_json(body);
    });
}

void CurateWidget::load_image_preview(const SetImage& img) {
    if (!current_set_.has_value()) return;
    const auto epoch = ++preview_epoch_;
    const auto digest = QString::fromStdString(img.sha256);
    if (!digest.isEmpty() && previews_.contains(digest)) {
        preview_label_->setPixmap(*previews_.object(digest));
        return;
    }
    preview_label_->setText(tr("Loading…"));
    if (previews_loading_.contains(digest)) return;
    if (!digest.isEmpty()) previews_loading_.insert(digest);
    const auto url = set_image_png_url(current_set_->id, img.name, img.bucket);
    get_raw(url, [this, epoch, digest, url](bool ok, const QByteArray& bytes, const QString&) {
        previews_loading_.remove(digest);
        QPixmap px;
        if (ok && px.loadFromData(bytes)) {
            px = px.scaled(300, 300, Qt::KeepAspectRatio, Qt::SmoothTransformation);
            if (!digest.isEmpty()) previews_.insert(digest, new QPixmap(px));
        }
        // A digest names the pixels, so the reply is right for whatever image shows it now.
        const auto now = selected_image();
        const bool wanted = digest.isEmpty()
                                ? epoch == preview_epoch_
                                : now && now->sha256 == digest.toStdString();
        if (!wanted) return;
        // The image was moved while its old address was being asked for.
        if (px.isNull() && now && set_image_png_url(current_set_->id, now->name, now->bucket) != url)
            return load_image_preview(*now);
        if (px.isNull()) preview_label_->setText("Preview unavailable");
        else preview_label_->setPixmap(px);
    });
}

std::optional<SetImage> CurateWidget::selected_image() const {
    const int row = images_list_->currentRow();
    if (row < 0 || static_cast<size_t>(row) >= visible_images_.size()) return std::nullopt;
    return visible_images_[static_cast<size_t>(row)];
}

CurateScreen::CurateScreen(QWidget* parent) : parent_(parent) {}

rp::dashboard::ScreenDescriptor CurateScreen::descriptor() const {
    return {
        "curate",
        "Curate",
        "Creation & Pipeline",
        "Art sets inbox/kept/rejected triage, captions, ratings, promote, and catalog curation",
    };
}

QWidget* CurateScreen::widget() {
    if (!widget_) widget_ = new CurateWidget(parent_);
    return widget_;
}

void CurateScreen::attach(const rp::dashboard::ScreenContext& ctx) {
    ctx_ = ctx;
    if (!widget_) widget_ = new CurateWidget(parent_);
    widget_->set_api_client(ctx_.api);
    widget_->navigate_ = ctx.navigate;
    QObject::connect(widget_, &CurateWidget::status_message, widget_, [this](const QString& msg) {
        if (ctx_.set_status) ctx_.set_status(msg.toStdString());
    });
}

void CurateScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
    if (!widget_) return;
    // The Editor says when it changed the image, so its new bytes do not count as someone else's.
    const auto back = ArtSelection::read(request);
    if (back && request.params.count("edited"))
        widget_->expect_new_bytes(back->set, back->image, request.params.at("edited"));
    // The reload keeps the selected image, scroll, filter and unsaved text.
    widget_->refresh_all();
    if (const auto it = request.params.find("set"); it != request.params.end() && !it->second.empty()) {
        widget_->load_set_detail(it->second);
    }
}

void CurateScreen::on_deactivated() {}

}  // namespace rp::dashboard::curate
