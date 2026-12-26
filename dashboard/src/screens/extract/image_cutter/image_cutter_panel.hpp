#pragma once

#include "auto_panels.hpp"
#include "image_cutter_model.hpp"
#include "screens/extract/gallery/gallery_model.hpp"
#include "ui/frame/background_job.hpp"

#include <QDateTime>
#include <QImage>
#include <QWidget>

#include <atomic>
#include <map>
#include <memory>
#include <string>
#include <vector>

class QCheckBox;
class QComboBox;
class QLabel;
class QLineEdit;
class QProgressBar;
class QPushButton;
class QScrollArea;
class QSpinBox;

namespace rp::dashboard::extract {

// Interactive QPainter canvas showing the loaded sheet image + numbered cut grid overlay.
class SheetOverlayCanvas : public QWidget {
    Q_OBJECT

  public:
    explicit SheetOverlayCanvas(QWidget* parent = nullptr);

    void set_image(const QImage& image);
    void set_rects(const std::vector<SheetCutRect>& rects);
    void set_panels(const std::vector<DetectedPanel>& panels);
    const std::vector<DetectedPanel>& panels() const { return panels_; }
    void move_panel_vertex(int panel_index, int vertex_index, const QPoint& img_pos);
    void set_fit_mode(bool fit, const QSize& viewport_size = QSize());
    void set_zoom(double zoom);
    double zoom() const { return zoom_; }
    bool fit_mode() const { return fit_mode_; }

  signals:
    void panel_vertex_moved(int panel_index, int vertex_index, const QPoint& img_pos);

  protected:
    void paintEvent(QPaintEvent* event) override;
    void mousePressEvent(QMouseEvent* event) override;
    void mouseMoveEvent(QMouseEvent* event) override;
    void mouseReleaseEvent(QMouseEvent* event) override;

  private:
    void update_canvas_size(const QSize& viewport_size = QSize());

    QImage image_;
    std::vector<SheetCutRect> rects_;
    std::vector<DetectedPanel> panels_;
    int drag_panel_{-1};
    int drag_vertex_{-1};
    double zoom_{1.0};
    bool fit_mode_{true};
    QSize last_viewport_;
};

// Native Image Sheet Cutter sub-tab (parity row 115):
// Load a strip / grid image, Vertical / Horizontal / Grid arrangement, frame W/H,
// offset X/Y, spacing X/Y, include partial, Fit / 1:1 / Zoom overlay canvas,
// exports `{stem}_f{NNN}.png` with live progress bar + Cancel, persisted config.
class ImageCutterPanel : public QWidget {
    Q_OBJECT

  public:
    explicit ImageCutterPanel(QWidget* parent = nullptr);

    ImageCutterConfig config() const;
    void set_config(const ImageCutterConfig& cfg);
    void set_default_out_root(const std::string& root) { default_out_root_ = root; }

    // Loading, finding panels, cutting and batch export run in the background.
    void load_image_file(const QString& path);
    void start_cut_now();
    // Stops a cut or a batch export after the file it is on; what was written is reported.
    void cancel_cut();
    bool is_running() const { return running_; }
    size_t planned_rect_count() const { return planned_rects_.size(); }
    // The open page's panels. They are kept, but not drawn or cut, while another arrangement is chosen.
    const std::vector<DetectedPanel>& detected_panels() const { return detected_panels_; }
    SheetOverlayCanvas* overlay_canvas() const { return canvas_; }
    void export_batch_folder(const QString& folder_path, const QString& out_dir);
    void apply_panel_vertex_edit(int panel_index, int vertex_index, const QPoint& img_pos);
    // Drops the corners moved on the open page and searches it afresh.
    void find_panels_again();

  signals:
    void config_changed();
    void cut_completed(const std::vector<rp::dashboard::extract::GalleryItem>& items);
    void batch_finished(const rp::dashboard::extract::BatchPanelExportResult& result);
    void status_message(const QString& msg);

  protected:
    void resizeEvent(QResizeEvent* event) override;

  private slots:
    void on_browse_image();
    void on_browse_out_dir();
    void on_params_changed();
    void on_batch_folder_clicked();

  private:
    void refresh_overlay();
    bool auto_panels() const { return config_.arrangement == SheetArrangement::AutoPanels; }
    void find_panels();
    void forget_panels();
    void show_panels();
    void renumber_panels();
    void look_up_recorded_panels();
    EditedPage open_page() const { return {config_.source_path, detected_panels_, source_modified_}; }
    std::string resolve_target_out_dir() const;
    void begin_run();
    void finish_run(const QString& summary);

    ImageCutterConfig config_;
    std::string default_out_root_;
    QImage source_image_;
    std::vector<SheetCutRect> planned_rects_;
    std::vector<DetectedPanel> detected_panels_;
    bool recorded_{false};  // detected_panels_ were read from an earlier export and not changed since
    // The pages whose panels the user changed, by source_key_, until the application closes. No
    // panels means that the user asked for a new search.
    std::map<std::string, EditedPage> edited_;
    std::string source_key_;     // canonical path of the open image
    QDateTime source_modified_;  // when it was loaded

    QLineEdit* source_edit_{nullptr};
    QLineEdit* out_dir_edit_{nullptr};
    QComboBox* arrangement_combo_{nullptr};
    QComboBox* reading_order_combo_{nullptr};
    QPushButton* find_again_btn_{nullptr};
    QPushButton* batch_btn_{nullptr};
    QSpinBox* frame_w_spin_{nullptr};
    QSpinBox* frame_h_spin_{nullptr};
    QSpinBox* offset_x_spin_{nullptr};
    QSpinBox* offset_y_spin_{nullptr};
    QSpinBox* spacing_x_spin_{nullptr};
    QSpinBox* spacing_y_spin_{nullptr};
    QCheckBox* partial_check_{nullptr};
    QLabel* summary_label_{nullptr};
    QLabel* zoom_label_{nullptr};
    QPushButton* cut_btn_{nullptr};
    QPushButton* cancel_btn_{nullptr};
    QProgressBar* progress_bar_{nullptr};
    QScrollArea* scroll_area_{nullptr};
    SheetOverlayCanvas* canvas_{nullptr};

    bool running_{false};  // a cut or a batch export
    bool finding_{false};
    qint64 panels_for_{0};      // cache key of the image detected_panels_ belong to
    std::string numbered_for_;  // reading order of detected_panels_ and edited_
    bool updating_ui_{false};
    // Set by Cancel. The run still finishes its file and reports, unlike a cancelled job.
    std::shared_ptr<std::atomic<bool>> stop_;
    common::BackgroundJob load_job_;
    common::BackgroundJob find_job_{common::BackgroundJob::Kind::Process};
    common::BackgroundJob recorded_job_{common::BackgroundJob::Kind::Process};
    common::BackgroundJob run_job_{common::BackgroundJob::Kind::Process};
};

}  // namespace rp::dashboard::extract
