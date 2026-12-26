#pragma once

#include "gallery_model.hpp"

#include "core/contact_sheet_triage.hpp"

#include <QWidget>

#include <QImage>
#include <QString>

class QComboBox;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QRubberBand;
class QSlider;
class QTimer;

namespace rp::dashboard::extract {

class GalleryThumbLoader;
class LightboxDialog;

class ExtractGalleryPanel : public QWidget {
    Q_OBJECT

  public:
    explicit ExtractGalleryPanel(QWidget* parent = nullptr);
    ~ExtractGalleryPanel() override;

    void set_items(const std::vector<GalleryItem>& items, const std::string& run_id = "");
    void append_item(const GalleryItem& item);
    // Adds the items whose path is not shown yet, keeping the rest; returns how many were added.
    size_t append_items(const std::vector<GalleryItem>& items);
    void set_thumbnail_size(int px);
    int thumbnail_size() const { return thumb_size_px_; }

    const std::vector<GalleryItem>& visible_items() const { return visible_items_; }
    std::vector<GalleryItem> selected_items() const;
    void select_indices(const std::vector<size_t>& indices);
    void trigger_compare_selected();
    void open_lightbox_at(size_t index);
    LightboxDialog* lightbox() const { return lightbox_; }

    // Called after POST /extract/delete returns so the gallery updates and shows any partial-failure report.
    void apply_delete_response_json(const std::string& json_text);
    rp::dashboard::ContactSheetTriage& triage() { return triage_; }
    const rp::dashboard::ContactSheetTriage& triage() const { return triage_; }
    bool apply_triage_key(QKeyEvent* event);

  signals:
    void jump_to_source_time_requested(int64_t t_ms);
    void reload_extraction_params_requested(const QString& run_id);
    void delete_paths_requested(const QString& json_payload);
    void send_to_stitch_requested(const QString& inputs_param);
    void send_existing_frames_manifest_requested(const QString& manifest_json);
    void run_and_stitch_requested();
    void compare_selected_requested(const QString& path_a, const QString& path_b);
    void load_output_dir_requested();
    void open_video_requested(const QString& path);
    void thumbnail_size_changed(int px);
    void status_message(const QString& message);

  protected:
    bool eventFilter(QObject* watched, QEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

  private slots:
    void rebuild_view();
    void on_context_menu(const QPoint& pos);
    void on_open_lightbox();
    void on_rename_selected();
    void on_copy_to_folder();
    void on_copy_paths();
    void on_export_paths_list();
    void on_delete_selected();
    void on_compare_selected();
    void on_send_to_stitch();
    void on_run_and_stitch();

  private:
    void sync_list_selection_from_state();
    void update_status_bar();
    void sync_triage_from_items();
    void request_visible_thumbs();
    void schedule_visible_thumbs();
    void on_thumb_ready(const QString& path, const QImage& image, quint64 generation);

    std::vector<GalleryItem> all_items_;
    std::vector<GalleryItem> visible_items_;
    std::string run_id_;
    GallerySelectionState selection_;
    rp::dashboard::ContactSheetTriage triage_;
    int thumb_size_px_{160};
    bool sort_ascending_{true};

    QLineEdit* search_edit_{nullptr};
    QTimer* search_debounce_{nullptr};
    QComboBox* sort_combo_{nullptr};
    QPushButton* sort_dir_btn_{nullptr};
    QSlider* thumb_slider_{nullptr};
    QListWidget* grid_view_{nullptr};
    QLabel* status_label_{nullptr};
    QRubberBand* rubber_band_{nullptr};
    QPoint rubber_origin_;
    bool dragging_marquee_{false};
    LightboxDialog* lightbox_{nullptr};
    GalleryThumbLoader* thumbs_{nullptr};
};

}  // namespace rp::dashboard::extract
