// M-UX-30 (#60) findings cards, edit verdicts and the passive review timer.
#include "dataset_screen.hpp"

#include <QGroupBox>
#include <QLabel>
#include <QLayout>
#include <QPushButton>
#include <QStringList>
#include <QVBoxLayout>

namespace rp::dashboard::dataset {

void DatasetWidget::render_findings() {
    if (!findings_layout_) return;
    while (QLayoutItem* item = findings_layout_->takeAt(0)) {
        if (QWidget* w = item->widget()) w->deleteLater();
        delete item;
    }
    if (cards_.empty()) {
        auto* empty = new QLabel("No set warnings.", findings_host_);
        findings_layout_->addWidget(empty);
        findings_layout_->addStretch(1);
        if (selection_label_) selection_label_->setText("No images selected.");
        return;
    }
    for (size_t i = 0; i < cards_.size(); ++i) {
        const FindingCard& card = cards_[i];
        auto* box = new QGroupBox(findings_host_);
        box->setObjectName(QStringLiteral("datasetFindingCard"));
        auto* lay = new QVBoxLayout(box);
        auto* text = new QLabel(
            QString("[%1] %2 · %3: %4")
                .arg(QString::fromStdString(card.warning.code),
                     QString::fromStdString(card.warning.bucket),
                     QString::fromStdString(card.warning.image),
                     QString::fromStdString(card.warning.message)),
            box);
        text->setWordWrap(true);
        text->setObjectName(QStringLiteral("datasetFindingText"));
        lay->addWidget(text);
        if (card.action == "select" && !card.select_images.empty()) {
            auto* btn = new QPushButton("Select these", box);
            btn->setObjectName(QStringLiteral("datasetFindingSelect"));
            const auto images = card.select_images;
            connect(btn, &QPushButton::clicked, this, [this, images] {
                selected_images_ = images;
                QStringList names;
                for (const auto& name : selected_images_) names << QString::fromStdString(name);
                selection_label_->setText("Selected: " + names.join(", "));
                if (!images.empty()) {
                    flush_review_timer();
                    begin_review_timing(images.front());
                }
            });
            lay->addWidget(btn);
        }
        findings_layout_->addWidget(box);
    }
    findings_layout_->addStretch(1);
    if (selection_label_) selection_label_->setText("No images selected.");
}

int DatasetWidget::finding_action_button_count() const {
    if (!findings_host_) return 0;
    return findings_host_->findChildren<QPushButton*>(QStringLiteral("datasetFindingSelect")).size();
}

bool DatasetWidget::note_field_change(const FieldChange& change) {
    if (change.field.empty()) return false;
    pending_change_ = change;
    if (change_label_) {
        change_label_->setText(QString("Change %1: %2 → %3. Expected: %4")
                                   .arg(QString::fromStdString(change.field),
                                        QString::fromStdString(change.old_value),
                                        QString::fromStdString(change.new_value),
                                        QString::fromStdString(change.expected_effect)));
    }
    render_verdict_state();
    return true;
}

bool DatasetWidget::record_edit_verdict(EditVerdict verdict) {
    if (!pending_change_.has_value()) return false;
    VerdictRecord record;
    record.id = utc_now_iso();
    record.change = *pending_change_;
    record.verdict = verdict;
    record.recorded_at = utc_now_iso();
    if (!data_root_.empty() && !append_verdict(data_root_, record)) return false;
    pending_change_.reset();
    const auto history = data_root_.empty() ? std::vector<VerdictRecord>{record}
                                            : load_verdicts(data_root_);
    const auto hint = structural_suggestion(history, record.change.field);
    structural_hint_ = hint.value_or(std::string{});
    if (citation_label_) citation_label_->setText(QString::fromStdString(verdict_history_citation(history)));
    render_verdict_state();
    return true;
}

void DatasetWidget::render_verdict_state() {
    const bool ready = pending_change_.has_value();
    if (better_btn_) better_btn_->setEnabled(ready);
    if (same_btn_) same_btn_->setEnabled(ready);
    if (worse_btn_) worse_btn_->setEnabled(ready);
    if (unsure_btn_) unsure_btn_->setEnabled(ready);
    if (hint_label_) {
        if (structural_hint_.empty()) {
            hint_label_->hide();
        } else {
            hint_label_->setText(QString::fromStdString(structural_hint_));
            hint_label_->show();
        }
    }
}

std::string DatasetWidget::citation() const {
    if (!citation_label_) return {};
    return citation_label_->text().toStdString();
}

void DatasetWidget::begin_review_timing(const std::string& asset) {
    if (asset.empty()) return;
    review_timer_.start(asset, utc_now_iso());
    review_elapsed_.start();
}

bool DatasetWidget::end_review_timing() {
    flush_review_timer();
    return true;
}

void DatasetWidget::flush_review_timer() {
    if (!review_timer_.running()) return;
    const long long ms = review_elapsed_.isValid() ? review_elapsed_.elapsed() : 0;
    auto span = review_timer_.stop(utc_now_iso(), ms);
    if (span.has_value() && !data_root_.empty()) append_review_span(data_root_, *span);
}

}  // namespace rp::dashboard::dataset
