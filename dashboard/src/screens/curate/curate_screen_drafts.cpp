// Keeps the place in the image list and unsaved Inspector text across reloads.
//
// `editing_` names the image the Caption, Tags and Rating fields belong to and what they were
// filled with; only text that differs from that is a draft. Drafts are kept by set and image
// name. The server keeps a name unique across a set's buckets, so a move does not change it.
#include "curate_screen.hpp"

#include <QComboBox>
#include <QGroupBox>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QScrollBar>
#include <QSignalBlocker>
#include <QSpinBox>
#include <QTextDocument>
#include <QTextEdit>
#include <QVBoxLayout>

#include <algorithm>

namespace rp::dashboard::curate {

namespace {

// A caption as the field gives it back: QTextEdit rewrites line endings and some spaces.
QString as_shown(const std::string& caption) {
    QTextDocument document;
    document.setPlainText(QString::fromStdString(caption));
    return document.toPlainText();
}

QString joined_tags(const SetImage& image) {
    QStringList tags;
    for (const auto& tag : image.tags) tags << QString::fromStdString(tag);
    return tags.join(", ");
}

int shown_rating(const SetImage& image) {
    return image.has_overseer_rating ? std::clamp(image.overseer_rating, 1, 5) : 3;
}

// Row of the image in `images`, in its old bucket if it is still there; -1 when it is gone.
int row_of(const std::vector<SetImage>& images, const std::string& name, Bucket bucket) {
    int found = -1;
    for (size_t i = 0; i < images.size(); ++i) {
        if (images[i].name != name) continue;
        if (images[i].bucket == bucket) return static_cast<int>(i);
        if (found < 0) found = static_cast<int>(i);
    }
    return found;
}

// An empty digest says nothing about the bytes, so it is never a change.
bool bytes_changed(const std::string& before, const std::string& now) {
    return !before.empty() && !now.empty() && before != now;
}

}  // namespace

std::vector<std::string> split_tags(const QString& raw) {
    std::vector<std::string> out;
    for (const QString& part : raw.split(',', Qt::SkipEmptyParts)) {
        const QString clean = part.trimmed();
        if (!clean.isEmpty()) out.push_back(clean.toStdString());
    }
    return out;
}

void CurateWidget::stash_draft() {
    if (!editing_) return;
    ImageDraft draft;
    draft.sha256 = editing_->sha256;
    if (caption_edit_->toPlainText() != editing_->caption) draft.caption = caption_edit_->toPlainText();
    if (tags_edit_->text() != editing_->tags) draft.tags = tags_edit_->text();
    if (rating_spin_->value() != editing_->rating) draft.rating = rating_spin_->value();
    const DraftKey key{editing_->set, editing_->image};
    if (draft.empty()) drafts_.erase(key);
    else drafts_[key] = std::move(draft);
}

// Drafts that no longer have an image to go back to, kept readable until discarded.
QWidget* CurateWidget::build_set_aside_box(QWidget* parent) {
    set_aside_box_ = new QGroupBox(tr("Unsaved text set aside"), parent);
    set_aside_box_->setObjectName("curateSetAside");
    auto* layout = new QVBoxLayout(set_aside_box_);
    set_aside_text_ = new QPlainTextEdit(set_aside_box_);
    set_aside_text_->setObjectName("curateSetAsideText");
    set_aside_text_->setReadOnly(true);
    set_aside_text_->setMinimumHeight(90);
    set_aside_text_->setMaximumHeight(110);
    layout->addWidget(set_aside_text_);
    auto* discard = new QPushButton(tr("Discard"), set_aside_box_);
    layout->addWidget(discard);
    connect(discard, &QPushButton::clicked, this, [this] {
        set_aside_text_->clear();
        set_aside_box_->hide();
    });
    set_aside_box_->hide();
    return set_aside_box_;
}

void CurateWidget::set_aside(const ImageDraft& draft, const QString& reason) {
    QStringList lines{reason};
    if (draft.caption) lines << tr("Caption: %1").arg(*draft.caption);
    if (draft.tags) lines << tr("Tags: %1").arg(*draft.tags);
    if (draft.rating) lines << tr("Rating: %1").arg(*draft.rating);
    // Newest first, so its reason and text are what the box shows.
    const QString earlier = set_aside_text_->toPlainText();
    if (!earlier.isEmpty()) lines << QString() << earlier;
    set_aside_text_->setPlainText(lines.join('\n'));
    set_aside_box_->show();
}

// Forgets drafts the server now holds and sets aside those whose image is gone or has new bytes.
bool CurateWidget::settle_drafts() {
    bool any_set_aside = false;
    for (auto it = drafts_.begin(); it != drafts_.end();) {
        auto& [key, draft] = *it;
        if (key.first != current_set_->id) {
            ++it;
            continue;
        }
        const QString name = QString::fromStdString(key.second);
        const int row = row_of(current_set_->images, key.second, Bucket::Inbox);
        if (row < 0) {
            set_aside(draft, tr("%1 is no longer in this set.").arg(name));
            any_set_aside = true;
        } else if (const SetImage& image = current_set_->images[static_cast<size_t>(row)];
                   bytes_changed(draft.sha256, image.sha256)) {
            set_aside(draft, tr("%1 changed after this was typed.").arg(name));
            any_set_aside = true;
        } else {
            if (draft.caption == as_shown(image.caption)) draft.caption.reset();
            if (draft.tags && split_tags(*draft.tags) == split_tags(joined_tags(image))) draft.tags.reset();
            if (draft.rating == shown_rating(image)) draft.rating.reset();
            draft.sha256 = image.sha256;
            if (!draft.empty()) {
                ++it;
                continue;
            }
        }
        it = drafts_.erase(it);
    }
    return any_set_aside;
}

void CurateWidget::drop_missing_sets() {
    const auto listed = [this](const std::string& id) {
        return std::any_of(sets_.begin(), sets_.end(), [&](const SetSummary& set) { return set.id == id; });
    };
    stash_draft();
    for (auto it = drafts_.begin(); it != drafts_.end();) {
        const auto& [key, draft] = *it;
        if (listed(key.first)) {
            ++it;
            continue;
        }
        set_aside(draft, tr("%1: its set “%2” no longer exists.")
                             .arg(QString::fromStdString(key.second), QString::fromStdString(key.first)));
        it = drafts_.erase(it);
    }
    if (current_set_ && !listed(current_set_->id)) {
        editing_.reset();
        current_set_.reset();
        rebuild_images_list();
    }
}

int CurateWidget::row_to_select(const std::vector<SetImage>& old_images, int old_row) const {
    if (visible_images_.empty()) return -1;
    if (!editing_ || editing_->set != current_set_->id) return 0;
    if (const int row = row_of(visible_images_, editing_->image, editing_->bucket); row >= 0) return row;
    // Gone from this list: the next image that is still in it, else the nearest one before.
    const int count = static_cast<int>(old_images.size());
    const auto still_listed = [&](int i) {
        const SetImage& image = old_images[static_cast<size_t>(i)];
        return row_of(visible_images_, image.name, image.bucket);
    };
    for (int i = old_row + 1; i < count; ++i)
        if (const int row = still_listed(i); row >= 0) return row;
    for (int i = std::min(old_row, count) - 1; i >= 0; --i)
        if (const int row = still_listed(i); row >= 0) return row;
    return 0;
}

void CurateWidget::rebuild_images_list() {
    const auto filter = parse_bucket_filter(bucket_filter_combo_->currentData().toString().toStdString())
                            .value_or(BucketFilter::All);
    const bool same_set = editing_ && current_set_ && editing_->set == current_set_->id;
    const bool same_list = same_set && filter == listed_filter_;
    const int old_row = images_list_->currentRow();
    const int old_scroll = images_list_->verticalScrollBar()->value();
    const auto old_images = std::move(visible_images_);
    listed_filter_ = filter;

    stash_draft();
    const bool any_set_aside = current_set_ && settle_drafts();
    visible_images_ = current_set_ ? filter_images(current_set_->images, filter) : std::vector<SetImage>{};
    const int row = row_to_select(old_images, old_row);
    const SetImage* selected = row < 0 ? nullptr : &visible_images_[static_cast<size_t>(row)];
    const bool same_place = same_list && selected && selected->name == editing_->image &&
                            selected->bucket == editing_->bucket;

    QString notice;
    if (same_set) {
        const QString name = QString::fromStdString(editing_->image);
        const int now = row_of(current_set_->images, editing_->image, editing_->bucket);
        const SetImage* image = now < 0 ? nullptr : &current_set_->images[static_cast<size_t>(now)];
        if (!image) notice = tr("%1 is no longer in this set.").arg(name);
        else if (bytes_changed(editing_->sha256, image->sha256)) notice = tr("%1 has changed.").arg(name);
        else if ((!selected || selected->name != image->name) && drafts_.count({editing_->set, editing_->image}))
            notice = tr("%1 is in %2. Its unsaved text is kept.")
                         .arg(name, QString::fromStdString(bucket_id(image->bucket)));
    }
    if (any_set_aside) notice += tr(" Unsaved text was set aside for you to copy.");

    {
        const QSignalBlocker blocker(images_list_);
        images_list_->clear();
        for (int i = 0; i < static_cast<int>(visible_images_.size()); ++i) images_list_->addItem(row_text(i));
        // Without this the list scrolls to the selection by itself, at once or when next shown.
        images_list_->setAutoScroll(false);
        images_list_->setCurrentRow(row);
        images_list_->setAutoScroll(true);
    }
    images_list_->doItemsLayout();
    if (same_list) images_list_->verticalScrollBar()->setValue(old_scroll);
    if (row >= 0 && !same_place) images_list_->scrollToItem(images_list_->item(row));
    show_selected_image();
    if (!notice.isEmpty()) set_status(notice.trimmed());
}

QString CurateWidget::row_text(int row) const {
    const SetImage& image = visible_images_[static_cast<size_t>(row)];
    QString text = QString("[%1] %2").arg(QString::fromStdString(bucket_id(image.bucket)),
                                          QString::fromStdString(image.name));
    if (image.has_overseer_rating) text += QString(" ★%1").arg(image.overseer_rating);
    if (row != images_list_->currentRow() && drafts_.count({current_set_->id, image.name}))
        text += tr(" · unsaved");
    return text;
}

void CurateWidget::on_image_selected() {
    if (!selected_image()) return;
    stash_draft();
    show_selected_image();
}

void CurateWidget::show_selected_image() {
    const auto image = selected_image();
    if (!image || !current_set_) {
        editing_.reset();
        ++preview_epoch_;
        caption_edit_->clear();
        tags_edit_->clear();
        rating_spin_->setValue(3);
        preview_label_->setPixmap(QPixmap());
        preview_label_->setText("No images in this bucket");
        image_meta_label_->clear();
        return;
    }
    image_meta_label_->setText(
        QString("%1 · %2×%3 · bucket=%4")
            .arg(QString::fromStdString(image->name), QString::number(image->width),
                 QString::number(image->height), QString::fromStdString(bucket_id(image->bucket))));

    const bool same = editing_ && editing_->set == current_set_->id && editing_->image == image->name;
    const auto found = drafts_.find({current_set_->id, image->name});
    const ImageDraft draft = found == drafts_.end() ? ImageDraft{} : found->second;
    EditedImage next{current_set_->id, image->name, image->sha256, image->bucket,
                     as_shown(image->caption), joined_tags(*image), shown_rating(*image)};
    // Fields already right are left alone, so a reload does not move the cursor. For another
    // image they are always set again: that also clears undo, which holds the old image's text.
    const QString caption = draft.caption.value_or(next.caption);
    if (!same || caption_edit_->toPlainText() != caption) caption_edit_->setPlainText(caption);
    const QString tags = draft.tags.value_or(next.tags);
    if (!same || split_tags(tags_edit_->text()) != split_tags(tags)) tags_edit_->setText(tags);
    else if (!draft.tags) next.tags = tags_edit_->text();  // saved as "a, b", still shown as typed
    rating_spin_->setValue(draft.rating.value_or(next.rating));
    editing_ = std::move(next);

    for (int row = 0; row < images_list_->count(); ++row) {
        const QString text = row_text(row);
        if (images_list_->item(row)->text() != text) images_list_->item(row)->setText(text);
    }
    load_image_preview(*image);
}

void CurateWidget::expect_new_bytes(const std::string& set_id, const std::string& image,
                                    const std::string& edit) {
    // The shell sends a route again for Back, and when the server returns: that is no new edit.
    if (edit == "0" || edit == last_edit_) return;
    last_edit_ = edit;
    if (editing_ && editing_->set == set_id && editing_->image == image) editing_->sha256.clear();
    if (const auto it = drafts_.find({set_id, image}); it != drafts_.end()) it->second.sha256.clear();
}

}  // namespace rp::dashboard::curate
