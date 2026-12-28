#include "media_screen.hpp"

#include <QCheckBox>
#include <QComboBox>
#include <QCryptographicHash>
#include <QEvent>
#include <QGroupBox>
#include <QHBoxLayout>
#include <QImage>
#include <QJsonDocument>
#include <QJsonObject>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QPixmap>
#include <QPointer>
#include <QPushButton>
#include <QResizeEvent>
#include <QShortcut>
#include <QSignalBlocker>
#include <QSizePolicy>
#include <QSpinBox>
#include <QSplitter>
#include <QVBoxLayout>

#include <algorithm>
#include <cctype>

namespace rp::dashboard::media {
namespace {

struct Preview {
    QImage image;  // at the size shown
    std::string sha256;
};

Preview decode_preview(const QByteArray& bytes) {
    const auto image = QImage::fromData(bytes);
    if (image.isNull()) return {};
    return {image.scaled(480, 480, Qt::KeepAspectRatio, Qt::SmoothTransformation),
            QCryptographicHash::hash(bytes, QCryptographicHash::Sha256).toHex().toStdString()};
}

}  // namespace

void MediaWidget::rebuild_file_list() {
    const QString kdata = kind_combo_->currentData().toString();
    std::optional<MediaKind> kind_filter;
    if (!kdata.isEmpty()) kind_filter = parse_media_kind(kdata.toStdString());

    visible_files_ = filter_media_files(listing_.files, kind_filter, unrev_check_->isChecked(),
                                        search_edit_->text().toStdString());
    const QString sort_id = sort_combo_ ? sort_combo_->currentData().toString() : QStringLiteral("name_asc");
    auto lower_name = [](const std::string& s) {
        std::string out = s;
        std::transform(out.begin(), out.end(), out.begin(),
                       [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
        return out;
    };
    if (sort_id == "name_desc") {
        std::stable_sort(visible_files_.begin(), visible_files_.end(),
                         [&](const MediaFileEntry& a, const MediaFileEntry& b) {
                             return lower_name(a.name) > lower_name(b.name);
                         });
    } else if (sort_id == "size_desc") {
        std::stable_sort(visible_files_.begin(), visible_files_.end(),
                         [](const MediaFileEntry& a, const MediaFileEntry& b) {
                             return a.size_bytes > b.size_bytes;
                         });
    } else if (sort_id == "unreviewed") {
        std::stable_sort(visible_files_.begin(), visible_files_.end(),
                         [&](const MediaFileEntry& a, const MediaFileEntry& b) {
                             const int pa = (!a.seen && !a.reviewed) ? 0 : (!a.reviewed ? 1 : 2);
                             const int pb = (!b.seen && !b.reviewed) ? 0 : (!b.reviewed ? 1 : 2);
                             if (pa != pb) return pa < pb;
                             return lower_name(a.name) < lower_name(b.name);
                         });
    } else {
        std::stable_sort(visible_files_.begin(), visible_files_.end(),
                         [&](const MediaFileEntry& a, const MediaFileEntry& b) {
                             return lower_name(a.name) < lower_name(b.name);
                         });
    }
    files_list_->blockSignals(true);
    files_list_->clear();
    for (const auto& f : visible_files_) {
        QString label = QString("[%1] %2").arg(QString::fromStdString(to_string(f.kind)),
                                               QString::fromStdString(f.name));
        if (!f.seen && !f.reviewed) label += " [NEW]";
        else if (f.reviewed) label += " [REV]";
        if (!f.worktree.empty()) label += QString(" (%1)").arg(QString::fromStdString(f.worktree));
        files_list_->addItem(label);
    }
    files_list_->blockSignals(false);
    const std::size_t shown = visible_files_.size();
    const std::size_t total = listing_.files.size();
    if (count_label_) {
        QString text = QString::fromStdString(format_showing_count(shown, total, "files"));
        if (listing_.truncated) text += QStringLiteral(" (listing truncated)");
        count_label_->setText(text);
    }
    const bool filter_active = (search_edit_ && !search_edit_->text().trimmed().isEmpty()) ||
                               (kind_combo_ && !kind_combo_->currentData().toString().isEmpty()) ||
                               (unrev_check_ && unrev_check_->isChecked());
    const QString empty = (listing_ready_ && shown == 0)
                              ? QString::fromStdString(media_empty_sentence(total, filter_active || total > 0))
                              : QString();
    if (empty_label_) {
        empty_label_->setText(empty);
        empty_label_->setVisible(!empty.isEmpty());
    }
    if (!visible_files_.empty()) {
        files_list_->setCurrentRow(0);  // currentRowChanged loads the preview
    } else {
        ++preview_generation_;
        preview_job_.cancel();
        displayed_sha256_.clear();
        preview_label_->setPixmap(QPixmap());
        preview_label_->setText(empty.isEmpty() ? QStringLiteral("Select a media file") : empty);
        info_label_->clear();
    }
}

std::optional<MediaFileEntry> MediaWidget::selected_file() const {
    const int row = files_list_->currentRow();
    if (row < 0 || static_cast<size_t>(row) >= visible_files_.size()) return std::nullopt;
    return visible_files_[static_cast<size_t>(row)];
}

void MediaWidget::fetch_file_preview_and_info(const MediaFileEntry& entry) {
    const auto generation = ++preview_generation_;
    preview_job_.cancel();
    const QPointer<MediaWidget> guard(this);
    displayed_sha256_.clear();
    note_edit_->clear();
    score_spin_->setValue(entry.score.value_or(3));
    wrong_check_->setChecked(entry.wrong_for_character);
    info_label_->setText(
        QString("%1 · %2 bytes · seen=%3 · reviewed=%4")
            .arg(QString::fromStdString(entry.rel_path), QString::number(entry.size_bytes),
                 QString(entry.seen ? "yes" : "no"), QString(entry.reviewed ? "yes" : "no")));

    if (entry.kind == MediaKind::Image) {
        preview_label_->setText(QStringLiteral("Loading image…"));
        get_raw(media_file_url(entry.root, entry.rel_path, entry.worktree),
                [this, guard, generation, expected = entry.sha256](bool ok, const QByteArray& bytes, const QString&) {
                    if (!guard || generation != preview_generation_) return;
                    if (!ok) {
                        preview_label_->setText(QStringLiteral("Could not load image."));
                        return;
                    }
                    preview_job_.start(
                        [bytes](const auto&) { return decode_preview(bytes); },
                        [this, expected](const Preview& shown) {
                            if (shown.image.isNull()) {
                                preview_label_->setText(QStringLiteral("Could not load image."));
                                return;
                            }
                            if (!expected.empty() && expected != shown.sha256) {
                                preview_label_->setText(QStringLiteral("Image changed. Refresh the listing to review it."));
                                return;
                            }
                            displayed_sha256_ = shown.sha256;
                            preview_label_->setPixmap(QPixmap::fromImage(shown.image));
                        });
                });
    } else {
        preview_label_->setPixmap(QPixmap());
        preview_label_->setText(QString("%1 asset: %2")
                                    .arg(QString::fromStdString(to_string(entry.kind)),
                                         QString::fromStdString(entry.name)));
    }

    get_raw(media_info_url(entry.root, entry.rel_path, entry.worktree),
            [this, guard, generation](bool ok, const QByteArray& bytes, const QString&) {
                if (!guard || generation != preview_generation_ || !ok) return;
                JsonValue v;
                if (rp::dashboard::json_util::json_parse(bytes.toStdString(), v)) {
                    const auto info = parse_media_info(v);
                    if (info.has_record) {
                        info_label_->setText(info_label_->text() + " · has take record");
                    }
                }
            });
}

void MediaWidget::mark_file_seen(const MediaFileEntry& entry) {
    if (entry.seen) return;
    post_json_val(media_seen_path(), build_media_seen_payload(entry.root, entry.rel_path, entry.worktree),
                  [](bool, const std::string&, const QString&) {});
}

void MediaWidget::on_root_changed() {
    current_root_ = root_combo_->currentData().toString().toStdString();
    if (!restoring_layout_) {
        rp::dashboard::common::LayoutStore::save_filter_string(
            "media", "root", QString::fromStdString(current_root_));
    }
    current_dir_.clear();
    load_dir(current_root_, "", worktree_);
}

void MediaWidget::reset_layout_state() {
    restoring_layout_ = true;
    {
        const QSignalBlocker b1(root_combo_);
        const QSignalBlocker b2(kind_combo_);
        const QSignalBlocker b3(unrev_check_);
        const QSignalBlocker b4(search_edit_);
        const QSignalBlocker b5(sort_combo_);
        if (int idx = root_combo_->findData("concepts"); idx >= 0) root_combo_->setCurrentIndex(idx);
        current_root_ = "concepts";
        kind_combo_->setCurrentIndex(0);
        unrev_check_->setChecked(false);
        search_edit_->clear();
        sort_combo_->setCurrentIndex(0);
    }
    if (splitter_) splitter_->setSizes({200, 260, 520});
    restoring_layout_ = false;
    rebuild_file_list();
}

QString MediaWidget::current_kind_filter() const {
    return kind_combo_ ? kind_combo_->currentData().toString() : QString();
}
bool MediaWidget::current_unreviewed_only() const {
    return unrev_check_ && unrev_check_->isChecked();
}
QString MediaWidget::current_search_filter() const {
    return search_edit_ ? search_edit_->text() : QString();
}
QString MediaWidget::current_sort_order() const {
    return sort_combo_ ? sort_combo_->currentData().toString() : QStringLiteral("name_asc");
}

void MediaWidget::set_filters_and_sort(const QString& kind, bool unreviewed_only, const QString& search,
                                       const QString& sort_order) {
    if (int idx = kind_combo_->findData(kind); idx >= 0) kind_combo_->setCurrentIndex(idx);
    unrev_check_->setChecked(unreviewed_only);
    search_edit_->setText(search);
    if (int idx = sort_combo_->findData(sort_order); idx >= 0) sort_combo_->setCurrentIndex(idx);
}

QString MediaWidget::showing_count_text() const {
    return count_label_ ? count_label_->text() : QString();
}

QString MediaWidget::empty_state_text() const {
    return empty_label_ ? empty_label_->text() : QString();
}

void MediaWidget::on_up_clicked() {
    const size_t slash = current_dir_.find_last_of('/');
    const std::string parent = (slash == std::string::npos) ? "" : current_dir_.substr(0, slash);
    load_dir(current_root_, parent, worktree_);
}

void MediaWidget::on_dir_activated() {
    auto* item = dirs_list_->currentItem();
    if (!item) return;
    const std::string child = item->text().toStdString();
    const std::string next = current_dir_.empty() ? child : (current_dir_ + "/" + child);
    load_dir(current_root_, next, worktree_);
}

void MediaWidget::on_file_selected() {
    const auto f = selected_file();
    if (!f.has_value()) return;
    fetch_file_preview_and_info(*f);
    mark_file_seen(*f);
}

void MediaWidget::on_mark_dir_seen() {
    post_json_val(media_seen_dir_path(),
                  build_media_seen_dir_payload(current_root_, current_dir_, true, worktree_),
                  [this](bool ok, const std::string& body, const QString& err) {
                      if (!ok) {
                          set_status("Mark folder read failed: " + err);
                          return;
                      }
                      JsonValue v;
                      if (rp::dashboard::json_util::json_parse(body, v)) {
                          const auto res = parse_media_seen_dir(v);
                          set_status(QString("Marked %1 new of %2 file(s) read across %3 folder(s).")
                                         .arg(res.marked)
                                         .arg(res.files)
                                         .arg(res.folders));
                      }
                      refresh_roots_and_list();
                  });
}

void MediaWidget::on_submit_verdict(const QString& verdict) {
    const auto f = selected_file();
    if (!f.has_value()) return;
    if (f->kind == MediaKind::Image && displayed_sha256_.empty()) {
        set_status(QStringLiteral("Load the image before saving a verdict."));
        return;
    }
    post_json_val(media_verdict_path(),
                  build_media_verdict_payload(f->root, f->rel_path, verdict.toStdString(),
                                              note_edit_->text().toStdString(),
                                              score_spin_->value(), true, f->worktree,
                                              wrong_check_->isChecked(), displayed_sha256_, f->revision),
                  [this, verdict](bool ok, const std::string&, const QString& err) {
                      if (!ok) set_status("Verdict failed: " + err);
                      else {
                          set_status("Saved verdict: " + verdict);
                          refresh_roots_and_list();
                      }
                  });
}

void MediaWidget::on_send_to_inspect() {
    const auto f = selected_file();
    if (!f.has_value()) return;
    const QString ref = QString::fromStdString(f->root + ":" + f->rel_path);
    emit open_in_inspect_requested(ref, QString::fromStdString(f->worktree));
}

}  // namespace rp::dashboard::media
