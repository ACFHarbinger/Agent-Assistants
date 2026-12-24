#pragma once

#include "export_model.hpp"
#include "screens/extract/queue/queue_model.hpp"

#include <QWidget>

class QCheckBox;
class QDoubleSpinBox;
class QLabel;
class QPushButton;
class QSpinBox;

namespace rp::dashboard::extract {

class ExtractExportPanel : public QWidget {
    Q_OBJECT

  public:
    explicit ExtractExportPanel(QWidget* parent = nullptr);

    void set_options(const ExtractOptionsState& opts);
    void set_settings(const ExtractSettings& settings);
    void set_video_duration_ms(int64_t duration_ms);
    void set_current_time_ms(int64_t t_ms);
    void set_status_text(const QString& text);
    int64_t video_duration_ms() const { return duration_ms_; }

    // Enable rules shared with the Extract screen's action strip (one source of truth).
    bool can_snapshot() const;
    bool can_extract() const;
    bool can_export() const;
    // Validate the effective output directory and confirm long runs before
    // returning a job body. Empty means the request was declined or invalid.
    QString extract_with(const ExtractOptionsState& options, int64_t duration_ms,
                         const ExtractSettings& settings);

  public slots:
    // Same paths as this panel's buttons: output-folder check and long-run confirmation.
    void on_snapshot();
    void on_export_gif();
    void on_export_mp4();

  signals:
    void snapshot_requested(const QString& json_payload);
    void snapshot_picker_requested();
    void extract_clicked();
    void extract_requested(const QString& json_body);
    void export_job_requested(const QString& format, const QString& json_payload);
    void hold_current_requested(rp::dashboard::extract::HoldKind kind);
    void export_params_changed(int gif_fps, double speed, bool keep_audio);
    // Emitted after the labels and enable states are recomputed.
    void actions_refreshed();

  private:
    void refresh_labels();
    bool confirm_if_needed(const LongRunConfirmation& check, const QString& title);

    ExtractOptionsState options_;
    ExtractSettings settings_;
    int64_t duration_ms_{0};
    int64_t current_t_ms_{0};

    QSpinBox* fps_spin_{nullptr};
    QDoubleSpinBox* speed_spin_{nullptr};
    QCheckBox* audio_check_{nullptr};
    QPushButton* snapshot_btn_{nullptr};
    QPushButton* pick_frame_btn_{nullptr};
    QPushButton* extract_btn_{nullptr};
    QPushButton* hold_btn_{nullptr};
    QPushButton* gif_btn_{nullptr};
    QPushButton* mp4_btn_{nullptr};
    QLabel* summary_label_{nullptr};
    QLabel* status_label_{nullptr};
};

}  // namespace rp::dashboard::extract
