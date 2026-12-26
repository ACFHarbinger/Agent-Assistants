#pragma once

#include "folder_thumb_cache.hpp"
#include "ui/frame/background_job.hpp"

#include <QImage>
#include <QStringList>
#include <QWidget>

#include <string>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QListWidget;

namespace rp::dashboard::extract {

// Thumbnail gallery of all videos in the opened episode folder (parity rows 3, 4, 5, 6; Lane 31):
// - Resizable responsive wrapping grid (no fixed height cap — lives inside Extract's vertical QSplitter)
// - Selectable thumbnail width (120 / 160 / 200 px), inline filename filter, Extracted-only toggle
// - Natural sort + "[extracted]" green border + active-video accent highlight
// - Off-UI-thread JPEG thumbnail generation & disk cache under `$ROGUE_PLAY_DATA/extract/_thumbs/`
// - Click opens video in tab; right-click Open or Close (whichever applies) / Open External.
// - Tiles of videos open in another player tab get a blue border.
class FolderMediaGridWidget : public QWidget {
    Q_OBJECT

  public:
    explicit FolderMediaGridWidget(QWidget* parent = nullptr);

    void set_folder(const std::string& folder_path,
                    const std::string& out_root,
                    const std::string& thumb_cache_dir);
    void clear_folder();

    void set_active_video_path(const QString& path);
    // Videos open in a player tab; their tiles get an "open" border and the menu offers Close.
    void set_open_video_paths(const QStringList& paths);
    bool is_open_video(const QString& path) const { return open_video_paths_.contains(path); }
    void set_thumbnail_width(int width_px);
    int thumbnail_width() const { return thumb_w_; }
    void set_filter_text(const QString& text);
    void set_extracted_only(bool enabled);

    int video_count() const { return static_cast<int>(entries_.size()); }
    int visible_video_count() const;
    int cached_thumb_count() const { return cached_count_; }
    const std::vector<FolderVideoEntry>& entries() const { return entries_; }
    QListWidget* list_widget() const { return grid_; }

  signals:
    void open_video_requested(const QString& path);
    void close_video_requested(const QString& path);
    void open_external_requested(const QString& path);

  private:
    void load_thumbs();
    void show_thumb(size_t index, const QImage& thumb);
    void update_thumb_status();
    void apply_filter();
    void refresh_item_pixmap(int index);
    static QPixmap build_tile_pixmap(const QImage& src, int w, int h, bool extracted, bool active,
                                     bool open = false);
    bool is_open_tile(const std::string& path) const;

    std::vector<FolderVideoEntry> entries_;
    std::vector<QImage> thumbs_;  // decoded, one per entry; null until loaded
    std::string thumb_cache_dir_;
    QString active_video_path_;
    QStringList open_video_paths_;
    int thumb_w_{120};
    int cached_count_{0};

    QLabel* header_label_{nullptr};
    QLineEdit* filter_edit_{nullptr};
    QCheckBox* extracted_only_chk_{nullptr};
    QComboBox* size_combo_{nullptr};
    QLabel* thumb_status_label_{nullptr};
    QListWidget* grid_{nullptr};

    common::BackgroundJob thumb_job_{common::BackgroundJob::Kind::Process};
};

}  // namespace rp::dashboard::extract
