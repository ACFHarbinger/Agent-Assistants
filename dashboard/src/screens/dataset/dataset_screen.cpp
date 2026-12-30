#include "dataset_screen.hpp"

#include "core/json/json.hpp"
#include "core/selection_manifest.hpp"
#include "ui/theme/theme_metrics.hpp"

#include <QFormLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QHeaderView>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QScrollArea>
#include <QStringList>
#include <QTableWidget>
#include <QVBoxLayout>

namespace rp::dashboard::dataset {

DatasetWidget::DatasetWidget(QWidget* parent) : QWidget(parent) {
    build_ui();
}

void DatasetWidget::set_data_root(const std::string& data_root) { data_root_ = data_root; }

void DatasetWidget::build_ui() {
    auto* root = new QVBoxLayout(this);
    ui::theme_gaps(this, root, nullptr, {"space_md"});

    auto* top_row = new QHBoxLayout();
    dataset_edit_ = new QLineEdit(this);
    dataset_edit_->setPlaceholderText("Optional dataset version id (blank = full catalog)");
    auto* refresh_btn = new QPushButton("Load Stats", this);
    top_row->addWidget(new QLabel("Dataset scope:", this));
    top_row->addWidget(dataset_edit_, 1);
    top_row->addWidget(refresh_btn);
    root->addLayout(top_row);

    auto* set_row = new QHBoxLayout();
    set_edit_ = new QLineEdit(this);
    set_edit_->setObjectName("datasetSetId");
    set_edit_->setPlaceholderText("Set slug for findings cards");
    auto* findings_btn = new QPushButton("Load Findings", this);
    findings_btn->setObjectName("datasetLoadFindings");
    set_row->addWidget(new QLabel("Set:", this));
    set_row->addWidget(set_edit_, 1);
    set_row->addWidget(findings_btn);
    root->addLayout(set_row);

    scope_label_ = new QLabel("Catalog stats not loaded yet.", this);
    root->addWidget(scope_label_);

    pass_rate_banner_ = new QLabel(this);
    pass_rate_banner_->setWordWrap(true);
    pass_rate_banner_->hide();
    root->addWidget(pass_rate_banner_);

    allowlist_banner_ = new QLabel(this);
    allowlist_banner_->setWordWrap(true);
    allowlist_banner_->setObjectName("datasetAllowlistBanner");
    allowlist_banner_->hide();
    root->addWidget(allowlist_banner_);

    summary_label_ = new QLabel(this);
    summary_label_->setWordWrap(true);
    root->addWidget(summary_label_);

    auto make_table = [this](const QString& col1) {
        auto* tbl = new QTableWidget(0, 2, this);
        tbl->setHorizontalHeaderLabels({col1, "Count"});
        tbl->verticalHeader()->setVisible(false);
        tbl->horizontalHeader()->setSectionResizeMode(0, QHeaderView::Stretch);
        tbl->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
        tbl->setEditTriggers(QAbstractItemView::NoEditTriggers);
        return tbl;
    };

    auto* grid = new QGridLayout();
    auto wrap_box = [this](const QString& title, QTableWidget* tbl) {
        auto* box = new QGroupBox(title, this);
        auto* lay = new QVBoxLayout(box);
        lay->addWidget(tbl);
        return box;
    };

    review_table_ = make_table("Review State");
    tier_table_ = make_table("Content Tier");
    media_table_ = make_table("Media Type");
    tags_table_ = make_table("Tag");
    blockers_table_ = make_table("Blocking Tag");
    skip_table_ = make_table("Skip Rule");

    grid->addWidget(wrap_box("By Review State", review_table_), 0, 0);
    grid->addWidget(wrap_box("By Content Tier", tier_table_), 0, 1);
    grid->addWidget(wrap_box("By Media Type", media_table_), 0, 2);
    grid->addWidget(wrap_box("Top Tags", tags_table_), 1, 0);
    grid->addWidget(wrap_box("Blocking Tags", blockers_table_), 1, 1);
    grid->addWidget(wrap_box("Skip Log", skip_table_), 1, 2);
    root->addLayout(grid, 1);

    auto* findings_box = new QGroupBox("Set findings", this);
    auto* findings_outer = new QVBoxLayout(findings_box);
    auto* scroll = new QScrollArea(findings_box);
    scroll->setWidgetResizable(true);
    findings_host_ = new QWidget(scroll);
    findings_layout_ = new QVBoxLayout(findings_host_);
    findings_layout_->addStretch(1);
    scroll->setWidget(findings_host_);
    findings_outer->addWidget(scroll);
    selection_label_ = new QLabel("No images selected.", findings_box);
    selection_label_->setObjectName("datasetSelection");
    selection_label_->setWordWrap(true);
    findings_outer->addWidget(selection_label_);
    root->addWidget(findings_box);

    auto* verdict_box = new QGroupBox("Edit verdict", this);
    auto* verdict_lay = new QVBoxLayout(verdict_box);
    auto* form = new QFormLayout();
    field_edit_ = new QLineEdit(verdict_box);
    field_edit_->setObjectName("datasetChangeField");
    old_edit_ = new QLineEdit(verdict_box);
    new_edit_ = new QLineEdit(verdict_box);
    effect_edit_ = new QLineEdit(verdict_box);
    form->addRow("Field", field_edit_);
    form->addRow("Old value", old_edit_);
    form->addRow("New value", new_edit_);
    form->addRow("Expected effect", effect_edit_);
    verdict_lay->addLayout(form);
    auto* note_btn = new QPushButton("Note single-field change", verdict_box);
    note_btn->setObjectName("datasetNoteChange");
    verdict_lay->addWidget(note_btn);
    change_label_ = new QLabel("No single-field change noted.", verdict_box);
    change_label_->setWordWrap(true);
    verdict_lay->addWidget(change_label_);
    auto* verdict_row = new QHBoxLayout();
    better_btn_ = new QPushButton("Better", verdict_box);
    same_btn_ = new QPushButton("Same", verdict_box);
    worse_btn_ = new QPushButton("Worse", verdict_box);
    unsure_btn_ = new QPushButton("Unsure", verdict_box);
    better_btn_->setObjectName("datasetVerdictBetter");
    same_btn_->setObjectName("datasetVerdictSame");
    worse_btn_->setObjectName("datasetVerdictWorse");
    unsure_btn_->setObjectName("datasetVerdictUnsure");
    verdict_row->addWidget(better_btn_);
    verdict_row->addWidget(same_btn_);
    verdict_row->addWidget(worse_btn_);
    verdict_row->addWidget(unsure_btn_);
    verdict_lay->addLayout(verdict_row);
    hint_label_ = new QLabel(verdict_box);
    hint_label_->setObjectName("datasetStructuralHint");
    hint_label_->setWordWrap(true);
    hint_label_->hide();
    verdict_lay->addWidget(hint_label_);
    citation_label_ = new QLabel("verdict history: none", verdict_box);
    citation_label_->setObjectName("datasetVerdictCitation");
    citation_label_->setWordWrap(true);
    verdict_lay->addWidget(citation_label_);
    root->addWidget(verdict_box);

    status_label_ = new QLabel(this);
    status_label_->setWordWrap(true);
    root->addWidget(status_label_);
    status_strip_ = new rp::dashboard::common::ScreenStatusStrip(this);
    root->insertWidget(0, status_strip_);
    connect(status_strip_, &rp::dashboard::common::ScreenStatusStrip::retry_clicked, this,
            [this] { refresh(); });

    connect(refresh_btn, &QPushButton::clicked, this, &DatasetWidget::on_refresh_clicked);
    connect(dataset_edit_, &QLineEdit::returnPressed, this, &DatasetWidget::on_refresh_clicked);
    connect(findings_btn, &QPushButton::clicked, this, &DatasetWidget::on_load_findings_clicked);
    connect(note_btn, &QPushButton::clicked, this, &DatasetWidget::on_note_change_clicked);
    connect(better_btn_, &QPushButton::clicked, this, [this] { record_edit_verdict(EditVerdict::Better); });
    connect(same_btn_, &QPushButton::clicked, this, [this] { record_edit_verdict(EditVerdict::Same); });
    connect(worse_btn_, &QPushButton::clicked, this, [this] { record_edit_verdict(EditVerdict::Worse); });
    connect(unsure_btn_, &QPushButton::clicked, this, [this] { record_edit_verdict(EditVerdict::Unsure); });
    render_verdict_state();
}

void DatasetWidget::on_refresh_clicked() {
    refresh();
}

void DatasetWidget::on_load_findings_clicked() { load_findings(); }

void DatasetWidget::on_note_change_clicked() {
    FieldChange change;
    change.asset = set_id().empty() ? dataset_id() : set_id();
    change.field = field_edit_->text().trimmed().toStdString();
    change.old_value = old_edit_->text().toStdString();
    change.new_value = new_edit_->text().toStdString();
    change.expected_effect = effect_edit_->text().toStdString();
    note_field_change(change);
}

void DatasetWidget::set_dataset_id(const std::string& dataset_id) {
    if (dataset_edit_) dataset_edit_->setText(QString::fromStdString(dataset_id));
}

std::string DatasetWidget::dataset_id() const {
    return dataset_edit_ ? dataset_edit_->text().trimmed().toStdString() : std::string{};
}

void DatasetWidget::set_set_id(const std::string& set_id) {
    if (set_edit_) set_edit_->setText(QString::fromStdString(set_id));
}

std::string DatasetWidget::set_id() const {
    return set_edit_ ? set_edit_->text().trimmed().toStdString() : std::string{};
}

void DatasetWidget::show_import_notice(const QString& text) {
    if (status_label_) status_label_->setText(text);
}

uint64_t DatasetWidget::begin_stats_request(const std::string& requested_id) {
    const uint64_t seq = ++next_request_seq_;
    active_request_seq_ = seq;
    active_requested_id_ = requested_id;
    return seq;
}

void DatasetWidget::refresh() {
    const std::string raw_ds = dataset_edit_->text().trimmed().toStdString();
    const std::optional<std::string> ds = raw_ds.empty() ? std::nullopt : std::optional<std::string>(raw_ds);
    const std::string path = catalog_stats_url(ds);
    const uint64_t req_seq = begin_stats_request(raw_ds);
    ++in_flight_;

    QPointer<DatasetWidget> guard(this);
    api_.get_bytes(QString::fromStdString(path), [guard, req_seq, raw_ds](const rp::dashboard::ApiResponse& r) {
        if (!guard) return;
        // Drop stale completions from superseded requests (#599).
        if (req_seq != guard->active_request_seq_) return;
        if (!r.ok) {
            guard->in_flight_ = 0;
            guard->status_label_->setText("Catalog stats unavailable: " + r.error);
            emit guard->status_message("Catalog stats unavailable: " + r.error);
            guard->status_strip_->set_error(
                QStringLiteral("Catalog stats unavailable: %1").arg(r.error));
            return;
        }
        guard->in_flight_ = 0;
        guard->status_strip_->settle();
        if (!guard->apply_stats_json_for_request(req_seq, raw_ds, r.raw_body.toStdString())) {
            guard->status_label_->setText("Ignored invalid or mismatched /catalog/stats response.");
            return;
        }
        guard->status_label_->setText("Loaded catalog stats.");
        emit guard->status_message("Loaded catalog stats.");
    });
    if (!set_id().empty()) load_findings();
}

void DatasetWidget::load_findings() {
    const std::string slug = set_id();
    if (slug.empty()) {
        status_label_->setText("Enter a set slug to load findings.");
        return;
    }
    flush_review_timer();
    begin_review_timing(slug);
    QPointer<DatasetWidget> guard(this);
    api_.get_bytes(QString::fromStdString(set_warnings_url(slug)),
                   [guard](const rp::dashboard::ApiResponse& r) {
                       if (!guard) return;
                       if (!r.ok) {
                           guard->status_label_->setText("Set warnings unavailable: " + r.error);
                           return;
                       }
                       if (!guard->apply_warnings_json(r.raw_body.toStdString())) {
                           guard->status_label_->setText("Ignored invalid /sets warnings response.");
                       }
                   });
}

bool DatasetWidget::apply_stats_json_for_request(uint64_t req_seq,
                                                 const std::string& requested_id,
                                                 const std::string& body) {
    if (req_seq != active_request_seq_ || requested_id != active_requested_id_) return false;
    CatalogStats parsed;
    if (!catalog_stats_from_json(body, parsed)) return false;
    const std::string payload_id = !parsed.id.empty()
                                       ? parsed.id
                                       : parsed.dataset.value_or(std::string{});
    if (!requested_id.empty() && !payload_id.empty() && payload_id != requested_id) return false;
    stats_ = std::move(parsed);
    has_stats_ = true;
    render_stats();
    return true;
}

bool DatasetWidget::apply_stats_json(const std::string& body) {
    CatalogStats parsed;
    if (!catalog_stats_from_json(body, parsed)) return false;
    stats_ = std::move(parsed);
    has_stats_ = true;
    render_stats();
    return true;
}

bool DatasetWidget::apply_warnings_json(const std::string& body) {
    rp::dashboard::json::JsonValue root;
    if (!rp::dashboard::json::json_parse(body, root) || !root.is_object() ||
        !root.at("warnings").is_array()) {
        return false;
    }
    cards_ = rp::dashboard::dataset::finding_cards(warnings_from_json(body));
    selected_images_.clear();
    render_findings();
    return true;
}

void DatasetWidget::fill_count_table(QTableWidget* table,
                                     const std::vector<std::pair<std::string, long long>>& rows) {
    table->setRowCount(static_cast<int>(rows.size()));
    for (size_t i = 0; i < rows.size(); ++i) {
        table->setItem(static_cast<int>(i), 0, new QTableWidgetItem(QString::fromStdString(rows[i].first)));
        table->setItem(static_cast<int>(i), 1, new QTableWidgetItem(QString::number(rows[i].second)));
    }
}

void DatasetWidget::fill_tag_table(QTableWidget* table, const std::vector<TagCount>& rows) {
    table->setRowCount(static_cast<int>(rows.size()));
    for (size_t i = 0; i < rows.size(); ++i) {
        table->setItem(static_cast<int>(i), 0, new QTableWidgetItem(QString::fromStdString(rows[i].tag)));
        table->setItem(static_cast<int>(i), 1, new QTableWidgetItem(QString::number(rows[i].count)));
    }
}

void DatasetWidget::render_stats() {
    scope_label_->setText(
        QString("%1: %2 · %3 images · filter list %4")
            .arg(QString::fromStdString(scope_label(stats_)),
                 QString::fromStdString(scope_meta(stats_)), QString::number(stats_.images),
                 QString::fromStdString(stats_.list_version.empty() ? "—" : stats_.list_version)));

    const QString pct = QString::fromStdString(pass_rate_percent(stats_.filter_pass_rate));
    if (pass_rate_below_alarm(stats_.filter_pass_rate)) {
        pass_rate_banner_->setStyleSheet("color: #d9534f; font-weight: bold;");
        pass_rate_banner_->setText("ALARM: Filter pass rate " + pct + " is below 90.0% threshold.");
    } else {
        pass_rate_banner_->setStyleSheet("color: #2ea043; font-weight: bold;");
        pass_rate_banner_->setText("Filter pass rate: " + pct + " (healthy >= 90.0%)");
    }
    pass_rate_banner_->show();

    if (has_allowlist_defect(stats_)) {
        QStringList items;
        for (const auto& t : stats_.allowlist_as_blocker) items << QString::fromStdString(t);
        allowlist_banner_->setText("DEFECT: Allowlist tags appearing as blockers: " + items.join(", "));
        allowlist_banner_->show();
    } else {
        allowlist_banner_->hide();
    }

    QString summary = QString("Missing captions: %1 · Near-dup clusters: %2")
                          .arg(stats_.missing_captions)
                          .arg(stats_.near_dup_clusters);
    if (stats_.widths.has_value()) {
        summary += QString(" · Width range: %1–%2 px")
                       .arg(stats_.widths->first)
                       .arg(stats_.widths->second);
    }
    if (stats_.aesthetic_waifu_v3.has_value()) {
        summary += QString(" · Waifu v3 mean: %1")
                       .arg(QString::fromStdString(fixed2(stats_.aesthetic_waifu_v3->mean)));
    }
    if (stats_.aesthetic_v25.has_value()) {
        summary += QString(" · Aesthetic v2.5 mean: %1")
                       .arg(QString::fromStdString(fixed2(stats_.aesthetic_v25->mean)));
    }
    summary_label_->setText(summary);

    fill_count_table(review_table_, sorted_counts(stats_.by_review_state));
    fill_count_table(tier_table_, sorted_counts(stats_.by_content_tier));
    fill_count_table(media_table_, sorted_counts(stats_.by_media_type));
    fill_tag_table(tags_table_, stats_.tag_histogram);
    fill_tag_table(blockers_table_, stats_.blocking_tags);
    fill_count_table(skip_table_, sorted_counts(stats_.skip_log_by_rule));
}

DatasetScreen::DatasetScreen(QWidget* parent) : parent_(parent) {}

rp::dashboard::ScreenDescriptor DatasetScreen::descriptor() const {
    return {
        "dataset",
        "Dataset",
        "Dataset & Models",
        "Catalog stats histograms, aesthetic summaries, and dataset gate pass rate",
    };
}

QWidget* DatasetScreen::widget() {
    if (!widget_) widget_ = new DatasetWidget(parent_);
    return widget_;
}

void DatasetScreen::attach(const rp::dashboard::ScreenContext& ctx) {
    ctx_ = ctx;
    if (!widget_) widget_ = new DatasetWidget(parent_);
    widget_->set_api_client(ctx_.api);
    widget_->set_data_root(ctx_.data_root);
    QObject::connect(widget_, &DatasetWidget::status_message, widget_, [this](const QString& msg) {
        if (ctx_.set_status) ctx_.set_status(msg.toStdString());
    });
}

void DatasetScreen::on_activated(const rp::dashboard::NavigationRequest& request) {
    if (!widget_) return;
    auto it = request.params.find("dataset");
    if (it == request.params.end() || it->second.empty()) it = request.params.find("id");
    if (it != request.params.end() && !it->second.empty()) {
        widget_->set_dataset_id(it->second);
    }
    auto sit = request.params.find("set");
    if (sit != request.params.end() && !sit->second.empty()) {
        widget_->set_set_id(sit->second);
    }
    auto mit = request.params.find("manifest_json");
    if (mit != request.params.end() && !mit->second.empty()) {
        try {
            const auto sel = selection::Selection::from_json_bytes(QByteArray::fromStdString(mit->second));
            widget_->show_import_notice(
                QStringLiteral("Received selection manifest (%1 member(s), id=%2).")
                    .arg(sel.members().size())
                    .arg(QString::fromStdString(sel.manifest_id().toStdString())));
        } catch (const std::exception& ex) {
            widget_->show_import_notice(
                QStringLiteral("Rejected invalid selection manifest: %1").arg(ex.what()));
        }
    }
    widget_->refresh();
}

void DatasetScreen::on_deactivated() {
    if (widget_) widget_->end_review_timing();
}

}  // namespace rp::dashboard::dataset
