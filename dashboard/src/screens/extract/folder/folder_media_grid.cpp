#include "folder_media_grid.hpp"

#include "screens/extract/export/ffmpeg_job.hpp"
#include "ui/theme/theme_metrics.hpp"

#include <QCheckBox>
#include <QColor>
#include <QComboBox>
#include <QCoreApplication>
#include <QFontMetrics>
#include <QHBoxLayout>
#include <QIcon>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QListWidget>
#include <QMenu>
#include <QPainter>
#include <QPen>
#include <QPixmap>
#include <QSizePolicy>
#include <QVBoxLayout>

#include <algorithm>
#include <atomic>
#include <filesystem>

namespace rp::dashboard::extract {

namespace {

constexpr int kThumbW = 120;
constexpr int kThumbH = 68;

// A name of its own, so the ffmpeg of a folder that was just left cannot touch this one's file.
std::string unique_temp_path(const std::string& out_jpg) {
    static std::atomic<unsigned> serial{0};
    return out_jpg + "." + std::to_string(QCoreApplication::applicationPid()) + "-" +
           std::to_string(++serial) + ".tmp.jpg";
}

bool generate_video_thumb_jpeg(const common::BackgroundJob::Handle& job,
                               const std::string& video_path, const std::string& out_jpg) {
    namespace fs = std::filesystem;
    std::error_code ec;
    fs::create_directories(fs::path(out_jpg).parent_path(), ec);
    const std::string tmp_jpg = unique_temp_path(out_jpg);

    auto grab_frame = [&](const QString& ss_sec) -> bool {
        const QStringList args = {
            "-nostdin", "-hide_banner", "-loglevel", "error",
            "-ss", ss_sec,
            "-i", QString::fromStdString(video_path),
            "-frames:v", "1",
            "-vf", "scale=240:-2:flags=fast_bilinear",
            "-q:v", "5",
            "-y", QString::fromStdString(tmp_jpg),
        };
        return run_ffmpeg(job, args, 12000) && fs::exists(tmp_jpg, ec) && !ec &&
               fs::file_size(tmp_jpg, ec) > 0;
    };

    if (!grab_frame("3") && (job.cancelled() || !grab_frame("0"))) {
        fs::remove(tmp_jpg, ec);
        return false;
    }
    fs::rename(tmp_jpg, out_jpg, ec);
    if (ec) {
        fs::copy_file(tmp_jpg, out_jpg, fs::copy_options::overwrite_existing, ec);
        fs::remove(tmp_jpg, ec);
    }
    return fs::exists(out_jpg, ec) && !ec;
}

}  // namespace

FolderMediaGridWidget::FolderMediaGridWidget(QWidget* parent) : QWidget(parent) {
    setMinimumHeight(140);
    setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);

    auto* root = new QVBoxLayout(this);
    ui::theme_gaps(this, root, "space_xs", {"space_xs"});

    auto* hdr = new QHBoxLayout();
    ui::theme_gaps(this, hdr, "space_md");
    header_label_ = new QLabel("Available Media", this);
    header_label_->setStyleSheet("font-weight: 600;");
    filter_edit_ = new QLineEdit(this);
    filter_edit_->setPlaceholderText("Filter media…");
    filter_edit_->setClearButtonEnabled(true);
    filter_edit_->setMaximumWidth(200);
    extracted_only_chk_ = new QCheckBox("Extracted only", this);
    size_combo_ = new QComboBox(this);
    size_combo_->addItem("120 px", 120);
    size_combo_->addItem("160 px", 160);
    size_combo_->addItem("200 px", 200);
    size_combo_->setToolTip("Thumbnail size");
    thumb_status_label_ = new QLabel(this);
    thumb_status_label_->setObjectName("mutedLabel");
    hdr->addWidget(header_label_);
    hdr->addWidget(filter_edit_);
    hdr->addWidget(extracted_only_chk_);
    hdr->addWidget(size_combo_);
    hdr->addStretch(1);
    hdr->addWidget(thumb_status_label_);
    root->addLayout(hdr);

    grid_ = new QListWidget(this);
    grid_->setViewMode(QListView::IconMode);
    grid_->setResizeMode(QListView::Adjust);
    grid_->setMovement(QListView::Static);
    grid_->setWrapping(true);
    grid_->setUniformItemSizes(true);
    grid_->setIconSize(QSize(kThumbW, kThumbH));
    grid_->setGridSize(QSize(kThumbW + 14, kThumbH + 40));
    ui::theme_list_gap(grid_, "space_xs");
    grid_->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
    grid_->setContextMenuPolicy(Qt::CustomContextMenu);
    root->addWidget(grid_, 1);

    connect(filter_edit_, &QLineEdit::textChanged, this, [this](const QString&) { apply_filter(); });
    connect(extracted_only_chk_, &QCheckBox::toggled, this, [this](bool) { apply_filter(); });
    connect(size_combo_, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
        if (idx >= 0) set_thumbnail_width(size_combo_->itemData(idx).toInt());
    });

    connect(grid_, &QListWidget::itemClicked, this, [this](QListWidgetItem* item) {
        if (!item) return;
        const QString path = item->data(Qt::UserRole).toString();
        if (!path.isEmpty()) emit open_video_requested(path);
    });

    connect(grid_, &QListWidget::customContextMenuRequested, this, [this](const QPoint& pos) {
        auto* item = grid_->itemAt(pos);
        if (!item) return;
        const QString path = item->data(Qt::UserRole).toString();
        if (path.isEmpty()) return;
        QMenu menu(this);
        const bool open = open_video_paths_.contains(path) || path == active_video_path_;
        QAction* act_open = open ? nullptr : menu.addAction("Open Video");
        QAction* act_close = open ? menu.addAction("Close Video Tab") : nullptr;
        menu.addSeparator();
        auto* act_ext = menu.addAction("Open in External Player");
        QAction* chosen = menu.exec(grid_->viewport()->mapToGlobal(pos));
        if (chosen == nullptr) {
            return;
        } else if (chosen == act_open) {
            emit open_video_requested(path);
        } else if (chosen == act_close) {
            emit close_video_requested(path);
        } else if (chosen == act_ext) {
            emit open_external_requested(path);
        }
    });
}

QPixmap FolderMediaGridWidget::build_tile_pixmap(const QImage& src, int w, int h, bool extracted,
                                                 bool active, bool open) {
    QPixmap pm(w, h);
    pm.fill(QColor(24, 22, 26));
    QPainter p(&pm);
    p.setRenderHint(QPainter::SmoothPixmapTransform, true);
    if (!src.isNull()) {
        const QImage scaled =
            src.scaled(w, h, Qt::KeepAspectRatio, Qt::SmoothTransformation);
        const int x = (w - scaled.width()) / 2;
        const int y = (h - scaled.height()) / 2;
        p.drawImage(x, y, scaled);
    } else {
        p.setPen(QColor(130, 140, 158));
        p.drawText(pm.rect(), Qt::AlignCenter, "VIDEO");
    }
    if (active) {
        QPen pen(QColor(209, 86, 72));  // Velvet accent highlight for open video
        pen.setWidth(3);
        p.setPen(pen);
        p.drawRect(1, 1, w - 3, h - 3);
    } else if (open) {
        QPen pen(QColor(84, 160, 255));  // Open in another player tab
        pen.setWidth(3);
        p.setPen(pen);
        p.drawRect(1, 1, w - 3, h - 3);
    } else if (extracted) {
        QPen pen(QColor(46, 204, 113));
        pen.setWidth(3);
        p.setPen(pen);
        p.drawRect(1, 1, w - 3, h - 3);
    } else {
        p.setPen(QColor(72, 64, 76));
        p.drawRect(0, 0, w - 1, h - 1);
    }
    return pm;
}

void FolderMediaGridWidget::set_active_video_path(const QString& path) {
    if (active_video_path_ == path) return;
    active_video_path_ = path;
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
        refresh_item_pixmap(i);
    }
}

void FolderMediaGridWidget::set_open_video_paths(const QStringList& paths) {
    if (open_video_paths_ == paths) return;
    open_video_paths_ = paths;
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
        refresh_item_pixmap(i);
    }
}

bool FolderMediaGridWidget::is_open_tile(const std::string& path) const {
    return open_video_paths_.contains(QString::fromStdString(path));
}

void FolderMediaGridWidget::set_thumbnail_width(int width_px) {
    const int clamped = std::clamp(width_px, 100, 240);
    if (clamped == thumb_w_) return;
    thumb_w_ = clamped;
    const int thumb_h = std::max(56, (thumb_w_ * 9) / 16);
    grid_->setIconSize(QSize(thumb_w_, thumb_h));
    grid_->setGridSize(QSize(thumb_w_ + 16, thumb_h + 40));
    if (size_combo_) {
        const int idx = size_combo_->findData(thumb_w_);
        if (idx >= 0 && size_combo_->currentIndex() != idx) {
            size_combo_->blockSignals(true);
            size_combo_->setCurrentIndex(idx);
            size_combo_->blockSignals(false);
        }
    }
    const QFontMetrics fm(grid_->font());
    for (int i = 0; i < static_cast<int>(entries_.size()); ++i) {
        if (auto* item = grid_->item(i)) {
            const auto& e = entries_[static_cast<size_t>(i)];
            const QString full_name = QString::fromStdString(e.filename);
            item->setText(fm.elidedText((e.extracted ? "[✓] " : "") + full_name, Qt::ElideMiddle,
                                        thumb_w_ + 6));
        }
        refresh_item_pixmap(i);
    }
}

void FolderMediaGridWidget::set_filter_text(const QString& text) {
    if (filter_edit_) filter_edit_->setText(text);
    apply_filter();
}

void FolderMediaGridWidget::set_extracted_only(bool enabled) {
    if (extracted_only_chk_) extracted_only_chk_->setChecked(enabled);
    apply_filter();
}

int FolderMediaGridWidget::visible_video_count() const {
    if (!grid_) return 0;
    int count = 0;
    for (int i = 0; i < grid_->count(); ++i) {
        if (auto* item = grid_->item(i); item && !item->isHidden()) ++count;
    }
    return count;
}

void FolderMediaGridWidget::apply_filter() {
    if (!grid_) return;
    const QString query = filter_edit_ ? filter_edit_->text().trimmed().toLower() : QString();
    const bool ext_only = extracted_only_chk_ && extracted_only_chk_->isChecked();
    for (int i = 0; i < grid_->count() && i < static_cast<int>(entries_.size()); ++i) {
        const auto& e = entries_[static_cast<size_t>(i)];
        bool match = true;
        if (ext_only && !e.extracted) match = false;
        if (match && !query.isEmpty()) {
            const QString fname = QString::fromStdString(e.filename).toLower();
            if (!fname.contains(query)) match = false;
        }
        grid_->item(i)->setHidden(!match);
    }
}

void FolderMediaGridWidget::refresh_item_pixmap(int index) {
    if (index < 0 || index >= static_cast<int>(entries_.size()) || index >= grid_->count()) return;
    const auto& e = entries_[static_cast<size_t>(index)];
    const int thumb_h = std::max(56, (thumb_w_ * 9) / 16);
    const bool is_active =
        !active_video_path_.isEmpty() && active_video_path_.toStdString() == e.path;
    grid_->item(index)->setIcon(QIcon(
        build_tile_pixmap(thumbs_[static_cast<size_t>(index)], thumb_w_, thumb_h, e.extracted, is_active, is_open_tile(e.path))));
}

void FolderMediaGridWidget::set_folder(const std::string& folder_path,
                                       const std::string& out_root,
                                       const std::string& thumb_cache_dir) {
    thumb_job_.cancel();
    thumb_cache_dir_ = thumb_cache_dir;
    entries_ = scan_folder_videos(folder_path, out_root, thumb_cache_dir);
    thumbs_.assign(entries_.size(), QImage());
    cached_count_ = 0;
    grid_->clear();

    if (entries_.empty()) {
        header_label_->setText("Available Media (0 videos)");
        thumb_status_label_->clear();
        hide();
        return;
    }

    const int thumb_h = std::max(56, (thumb_w_ * 9) / 16);
    const QPixmap placeholder_normal = build_tile_pixmap(QImage(), thumb_w_, thumb_h, false, false);
    const QPixmap placeholder_extracted =
        build_tile_pixmap(QImage(), thumb_w_, thumb_h, true, false);
    const QFontMetrics fm(grid_->font());

    for (size_t i = 0; i < entries_.size(); ++i) {
        const auto& e = entries_[i];
        const QString full_name = QString::fromStdString(e.filename);
        const QString elided = fm.elidedText(
            (e.extracted ? "[✓] " : "") + full_name, Qt::ElideMiddle, thumb_w_ + 6);
        const bool is_active =
            !active_video_path_.isEmpty() && active_video_path_.toStdString() == e.path;

        const bool is_open = is_open_tile(e.path);
        const QPixmap tile = (is_active || is_open)
                           ? build_tile_pixmap(QImage(), thumb_w_, thumb_h, e.extracted, is_active,
                                               is_open)
                           : (e.extracted ? placeholder_extracted : placeholder_normal);
        auto* lw = new QListWidgetItem(QIcon(tile), elided, grid_);
        lw->setData(Qt::UserRole, QString::fromStdString(e.path));
        lw->setToolTip(QString::fromStdString(
            e.extracted ? (e.path + "\n(Already extracted)") : e.path));
    }

    header_label_->setText(QString("Available Media (%1 video%2 — click to open)")
                               .arg(entries_.size())
                               .arg(entries_.size() == 1 ? "" : "s"));
    update_thumb_status();
    apply_filter();
    show();
    load_thumbs();
}

void FolderMediaGridWidget::clear_folder() {
    thumb_job_.cancel();
    entries_.clear();
    thumbs_.clear();
    cached_count_ = 0;
    grid_->clear();
    hide();
}

void FolderMediaGridWidget::load_thumbs() {
    thumb_job_.start([this, entries = entries_](const common::BackgroundJob::Handle& job) {
        // `this` is only for the posted calls, which the job drops once the widget is gone.
        const auto load = [&](size_t index) {
            const QImage thumb(QString::fromStdString(entries[index].thumb_cache_path));
            if (thumb.isNull()) return false;
            job.post([this, index, thumb] { show_thumb(index, thumb); });
            return true;
        };
        std::vector<size_t> missing;
        for (size_t i = 0; i < entries.size() && !job.cancelled(); ++i) {
            if (!entries[i].thumb_cache_path.empty() && !load(i)) missing.push_back(i);
        }
        // Cap the generation pass so opening a folder of 300+ videos stays cheap.
        if (missing.size() > 48) missing.resize(48);
        for (const size_t i : missing) {
            if (job.cancelled()) return;
            if (generate_video_thumb_jpeg(job, entries[i].path, entries[i].thumb_cache_path)) load(i);
        }
    });
}

void FolderMediaGridWidget::show_thumb(size_t index, const QImage& thumb) {
    thumbs_[index] = thumb;
    refresh_item_pixmap(static_cast<int>(index));
    ++cached_count_;
    update_thumb_status();
}

void FolderMediaGridWidget::update_thumb_status() {
    thumb_status_label_->setText(
        QString("Thumbnails: %1/%2 cached").arg(cached_count_).arg(entries_.size()));
}

}  // namespace rp::dashboard::extract
