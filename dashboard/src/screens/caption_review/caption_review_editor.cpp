#include "caption_review_screen.hpp"

#include "member_gallery.hpp"

#include <QComboBox>
#include <QLabel>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QProgressBar>
#include <QPushButton>
#include <QShortcut>
#include <QSignalBlocker>
#include <QStyle>

#include <algorithm>

namespace rp::dashboard::caption_review {
namespace {

QString state_name(std::optional<bool> approved) {
    if (!approved) return QObject::tr("Pending");
    return *approved ? QObject::tr("Approved") : QObject::tr("Needs revision");
}

void restyle(QWidget* widget, const char* property, const char* value) {
    if (widget->property(property).toString() == value) return;
    widget->setProperty(property, value);
    widget->style()->unpolish(widget);
    widget->style()->polish(widget);
    widget->update();
}

void decision(QLabel* label, QPushButton* yes, QPushButton* no, std::optional<bool> approval) {
    label->setText(state_name(approval));
    restyle(label, "pillTone", !approval ? "muted" : *approval ? "ok" : "warn");
    yes->setChecked(approval == true);
    no->setChecked(approval == false);
    restyle(yes, "role", yes->isChecked() ? "primary" : "secondary");
    restyle(no, "role", no->isChecked() ? "primary" : "secondary");
}

void set_text(QPlainTextEdit* editor, const std::string& value) {
    const QSignalBlocker block(editor);
    editor->setPlainText(QString::fromStdString(value));
}

}  // namespace

void CaptionReviewWidget::bind_actions() {
    connect(reload_, &QPushButton::clicked, this, [this] {
        if (confirm_discard()) discover(bundle_id());
    });
    connect(save_, &QPushButton::clicked, this, [this] {
        request_review(bundle_id(), true);
    });
    connect(bundles_, &QComboBox::currentIndexChanged, this, [this](int index) {
        const auto id = bundles_->itemData(index).toString();
        if (id.isEmpty() || id == bundle_id()) return;
        if (confirm_discard()) {
            request_review(id, false);
        } else {
            const QSignalBlocker block(bundles_);
            bundles_->setCurrentIndex(bundles_->findData(bundle_id()));
        }
    });
    connect(brief_, &QPlainTextEdit::textChanged, this, [this] {
        review_.brief = brief_->toPlainText().toStdString();
        if (review_.approved == true) review_.approved.reset();
        update_summary();
    });
    connect(approve_brief_, &QPushButton::clicked, this, [this](bool on) {
        review_.approved = on ? std::optional<bool>(true) : std::nullopt;
        update_summary();
    });
    connect(revise_brief_, &QPushButton::clicked, this, [this](bool on) {
        review_.approved = on ? std::optional<bool>(false) : std::nullopt;
        update_summary();
    });
    // Editing an approved caption resets its approval. Keep the editor open while typing
    // and remove the now-pending row from an Approved view when the user moves on.
    connect(groups_, &QListWidget::currentItemChanged, this,
            [this](QListWidgetItem*, QListWidgetItem* previous) {
        if (!previous) return;
        const int row = groups_->row(previous);
        if (row >= 0) {
            const auto filter = static_cast<Filter>(filter_->currentIndex());
            const auto& entry = review_.groups.at(row);
            const bool show = filter == Filter::Flagged ? flagged(review_, entry) : matches(entry, filter);
            if (!show) previous->setHidden(true);
        }
    });
    connect(groups_, &QListWidget::currentRowChanged, this, &CaptionReviewWidget::select_group);
    connect(filter_, &QComboBox::currentIndexChanged, this, [this] {
        apply_filter(groups_->currentRow());
    });
    connect(shared_, &QPlainTextEdit::textChanged, this, [this] {
        if (auto* current = group()) {
            current->caption = shared_->toPlainText().toStdString();
            if (current->approved == true) current->approved.reset();
            update_summary();
        }
    });
    connect(approve_, &QPushButton::clicked, this, [this] { decide(true); });
    connect(revise_, &QPushButton::clicked, this, [this] { decide(false); });
    connect(reset_, &QPushButton::clicked, this, [this] {
        if (auto* current = group()) {
            const int row = groups_->currentRow();
            *current = original_.groups.at(row);
            set_text(shared_, current->caption);
            select_member();
            update_summary();
            apply_filter(row);
        }
    });
    connect(member_, &QComboBox::currentIndexChanged, this, &CaptionReviewWidget::select_member);
    connect(override_, &QPlainTextEdit::textChanged, this, &CaptionReviewWidget::update_override);
    connect(clear_, &QPushButton::clicked, override_, &QPlainTextEdit::clear);
    connect(gallery_, &MemberGallery::member_selected, this, [this](const QString& name) {
        member_->setCurrentIndex(member_->findData(name));
    });
    connect(gallery_, &MemberGallery::override_requested, this, [this](const QString& name) {
        const int index = member_->findData(name);
        if (index < 0) return;
        member_->setCurrentIndex(index);
        override_->setFocus();
    });

    const auto shortcut = [this](const QString& key, auto action) {
        auto* sc = new QShortcut(QKeySequence(key), this);
        sc->setContext(Qt::WidgetWithChildrenShortcut);
        connect(sc, &QShortcut::activated, this, [this, action] {
            if (!busy_ && !review_.bundle.empty()) action();
        });
    };
    shortcut("Ctrl+S", [this] { save_->click(); });
    shortcut("Ctrl+Return", [this] { approve_->click(); });
    shortcut("Ctrl+Shift+Return", [this] { revise_->click(); });
    shortcut("Ctrl+Enter", [this] { approve_->click(); });
    shortcut("Ctrl+Shift+Enter", [this] { revise_->click(); });
    shortcut("Alt+Backspace", [this] { reset_->click(); });
    shortcut("Alt+Down", [this] { navigate(1); });
    shortcut("Alt+Up", [this] { navigate(-1); });
}

void CaptionReviewWidget::status(const QString& message, const char* tone) {
    status_->setText(message);
    restyle(status_, "tone", tone);
}

Group* CaptionReviewWidget::group() {
    const auto row = groups_->currentRow();
    return row < 0 ? nullptr : &review_.groups.at(row);
}

void CaptionReviewWidget::rebuild_groups(const QString& keep_file) {
    set_text(brief_, review_.brief);
    // Saving a per-image caption can split a group. Follow the filename, not the row.
    const QSignalBlocker block(groups_);
    groups_->clear();
    int preferred = 0;
    const auto file = keep_file.toStdString();
    for (const auto& entry : review_.groups) {
        const int row = groups_->count();
        auto* item = new QListWidgetItem(groups_);
        item->setSizeHint(QSize(0, std::max(62, fontMetrics().lineSpacing() * 2 + 12)));
        update_row(row);
        if (std::find(entry.files.begin(), entry.files.end(), file) != entry.files.end())
            preferred = row;
    }
    apply_filter(preferred);
    if (!keep_file.isEmpty()) {
        const int index = member_->findData(keep_file);
        if (index >= 0) member_->setCurrentIndex(index);
    }
    for (int i = 0; i < groups_->count(); ++i) {
        const auto& file = review_.groups.at(i).files.front();
        gallery_->load_lead(bundle_id(), QString::fromStdString(file), groups_, i);
    }
}

void CaptionReviewWidget::apply_filter(int preferred) {
    const QSignalBlocker block(groups_);
    const auto filter = static_cast<Filter>(filter_->currentIndex());
    int first = -1;
    int next = -1;
    for (int i = 0; i < groups_->count(); ++i) {
        const auto& entry = review_.groups.at(i);
        const bool show = filter == Filter::Flagged ? flagged(review_, entry) : matches(entry, filter);
        groups_->item(i)->setHidden(!show);
        if (show && first < 0) first = i;
        if (show && next < 0 && i >= preferred) next = i;
    }
    const int row = next < 0 ? first : next;
    if (groups_->currentRow() != row) {
        groups_->setCurrentRow(row);
        select_group(row);
    } else if (row < 0) {
        select_group(-1);
    }
}

void CaptionReviewWidget::navigate(int direction) {
    const auto filter = static_cast<Filter>(filter_->currentIndex());
    for (int i = groups_->currentRow() + direction; i >= 0 && i < groups_->count(); i += direction) {
        const auto& entry = review_.groups.at(i);
        const bool show = filter == Filter::Flagged ? flagged(review_, entry) : matches(entry, filter);
        if (show) {
            groups_->setCurrentRow(i);
            return;
        }
    }
}

void CaptionReviewWidget::select_group(int row) {
    detail_->setVisible(row >= 0);
    empty_->setVisible(row < 0 && !review_.bundle.empty());
    QStringList names;
    if (row >= 0) {
        const auto& entry = review_.groups.at(row);
        for (const auto& file : entry.files) names.append(QString::fromStdString(file));
        set_text(shared_, entry.caption);
        groups_->scrollToItem(groups_->item(row));
    }
    {
        const QSignalBlocker block(member_);
        member_->clear();
        for (const auto& name : names) member_->addItem(name, name);
    }
    gallery_->show_group(bundle_id(), names);
    select_member();
    update_summary();
}

void CaptionReviewWidget::select_member() {
    if (auto* current = group()) {
        const auto it = current->overrides.find(member_->currentData().toString().toStdString());
        set_text(override_, it == current->overrides.end() ? std::string{} : it->second);
        update_summary();
    }
}

void CaptionReviewWidget::update_override() {
    if (auto* current = group()) {
        const auto file = member_->currentData().toString().toStdString();
        const auto text = override_->toPlainText().toStdString();
        if (text.empty()) current->overrides.erase(file);
        else current->overrides[file] = text;
        if (current->approved == true) current->approved.reset();
        update_summary();
    }
}

void CaptionReviewWidget::decide(bool approve) {
    if (auto* current = group()) {
        if (current->approved == approve) current->approved.reset();
        else current->approved = approve;
        update_summary();
        apply_filter(groups_->currentRow());
    }
}

void CaptionReviewWidget::update_row(int row) {
    auto* item = groups_->item(row);
    const auto& entry = review_.groups.at(row);
    const bool changed = !(entry == original_.groups.at(row));
    const auto count = entry.files.size();
    QString title = tr("Group %1  ·  %2").arg(row + 1)
        .arg(count == 1 ? tr("1 image") : tr("%1 images").arg(count));
    if (changed) title += "  *";
    QString state = state_name(entry.approved);
    if (flagged(review_, entry)) state += tr("  ·  ⚑ Flagged");
    const int tokens = caption_tokens(review_, entry, entry.caption);
    state += tr("  ·  %1 / %2 tokens").arg(tokens).arg(review_.tokens.limit > 0 ? review_.tokens.limit : 75);
    item->setText(title + "\n" + state);
}

void CaptionReviewWidget::update_summary() {
    const auto tally = progress(review_);
    progress_->setText(tr("%1 / %2 groups approved  ·  %3 flagged")
                           .arg(tally.approved).arg(tally.total).arg(tally.flagged));
    restyle(progress_, "tone", tally.flagged ? "warn" : "secondary");
    bar_->setRange(0, std::max(tally.total, 1));
    bar_->setValue(tally.approved);
    const bool modified = dirty();
    dirty_->setText(modified ? tr("Unsaved changes") : QString{});
    restyle(dirty_, "tone", "warn");
    save_->setEnabled(!busy_ && modified);
    decision(brief_state_, approve_brief_, revise_brief_, review_.approved);
    if (auto* current = group()) {
        const int row = groups_->currentRow();
        update_row(row);
        heading_->setText(tr("Group %1").arg(row + 1) + (flagged(review_, *current) ? tr("  ·  ⚑ Flagged") : ""));
        restyle(heading_, "tone", flagged(review_, *current) ? "warn" : "secondary");
        const int limit = review_.tokens.limit > 0 ? review_.tokens.limit : 75;
        const int shared_tokens = caption_tokens(review_, *current, current->caption);
        const bool shared_over = over_clip_limit(shared_tokens, limit);
        tokens_->setText(shared_over
                             ? tr("%1 / %2 CLIP tokens  ·  over the trainer limit").arg(shared_tokens).arg(limit)
                             : tr("%1 / %2 CLIP tokens").arg(shared_tokens).arg(limit));
        restyle(tokens_, "tone", shared_over ? "warn" : "secondary");
        const auto file = member_->currentData().toString().toStdString();
        const auto effective = current->effective(file);
        const int override_count = caption_tokens(review_, *current, effective);
        const bool override_over = over_clip_limit(override_count, limit);
        override_tokens_->setText(
            override_over ? tr("%1 / %2 CLIP tokens  ·  over the trainer limit").arg(override_count).arg(limit)
                          : tr("%1 / %2 CLIP tokens").arg(override_count).arg(limit));
        restyle(override_tokens_, "tone", override_over ? "warn" : "secondary");
        decision(state_, approve_, revise_, current->approved);
        reset_->setEnabled(!(*current == original_.groups.at(row)));
        clear_->setEnabled(!override_->toPlainText().isEmpty());
        override_->setPlaceholderText(tr("Using the shared caption. Type here for this image only."));
    }
}

}  // namespace rp::dashboard::caption_review
