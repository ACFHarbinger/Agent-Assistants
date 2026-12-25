#pragma once

#include "stitch_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include <QTimer>
#include <QWidget>

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/contact_sheet_triage.hpp"
#include "core/screen.h"

#include "net/api_link.hpp"

class QCheckBox;
class QComboBox;
class QEvent;
class QKeyEvent;
class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;

namespace rp::dashboard::stitch {

class StitchWidget : public QWidget {
    Q_OBJECT

  public:
    explicit StitchWidget(QWidget* parent = nullptr);

    void set_api_client(rp::dashboard::ApiClient* api) { api_.use(api); }

    StitchFormState form_state() const;
    void set_form_state(const StitchFormState& state);
    void apply_inputs_param(const std::string& inputs_param);
    void apply_navigation_request(const rp::dashboard::NavigationRequest& req);
    void apply_extract_run_frames_json(const std::string& run_id,
                                       const std::vector<std::string>& frame_ids,
                                       const std::string& json_text,
                                       bool append_mode = false);
    QString member_preview_banner_text() const;
    void set_known_output_paths(const std::vector<std::string>& paths);
    void apply_job_json(const std::string& json_text);
    void apply_recent_jobs_json(const std::string& json_text);
    void refresh_recent_jobs();
    void submit_current_job();
    rp::dashboard::ContactSheetTriage& triage() { return triage_; }

    const std::optional<StitchJobRecord>& active_job() const { return active_job_; }
    const std::vector<StitchJobRecord>& recent_jobs() const { return recent_jobs_; }

  signals:
    void fetch_extract_run_frames_requested(const QString& run_id, const QStringList& frame_ids);
    void submit_stitch_job_requested(const QString& json_body);
    void cancel_stitch_job_requested(const QString& job_id);
    void open_workspace_requested(const QString& output_path);
    void open_inspect_requested(const QString& target_uri);
    void status_message(const QString& msg);

  protected:
    void keyPressEvent(QKeyEvent* event) override;
    bool eventFilter(QObject* watched, QEvent* event) override;

  private slots:
    void on_add_images();
    void on_add_draft();
    void on_move_up();
    void on_move_down();
    void on_remove_input();
    void on_reverse_inputs();
    void on_clear_inputs();
    void on_browse_out_dir();
    void on_control_changed();
    void on_submit();
    void on_cancel();
    void on_copy_output_path();
    void on_open_workspace();
    void on_open_inspect();
    void on_recent_job_selected();
    void on_poll_active_job();
    void on_preview_triage();
    void on_drop_frame();
    void on_split_cut();
    void on_pin_region();
    void on_triage_row_clicked();

  private:
    void rebuild_inputs_list();
    void rebuild_recent_jobs_list();
    void rebuild_triage_strip();
    void submit_triage_body(const JsonValue& body);
    int selected_triage_frame() const;
    void update_preview_pixmap();
    void refresh_ui();
    void update_member_preview_banner();
    void apply_direct_items(std::vector<StitchInputItem> incoming,
                            bool append_mode,
                            const std::string& stem_source = "");
    bool apply_manifest_bytes(const QByteArray& bytes,
                              bool append_mode,
                              const std::string& base_dir,
                              std::optional<StitchMode> explicit_stitch_mode);
    void fetch_extract_run_frames_http(const std::string& run_id,
                                       const std::vector<std::string>& frame_ids,
                                       bool append_mode = false);
    void submit_stitch_job_http(const std::string& json_body);
    void cancel_stitch_job_http(const std::string& job_id);
    void get_raw(const std::string& path,
                 std::function<void(bool, const QByteArray&, const QString&)> cb);
    void post_json_raw(const std::string& path, const std::string& body,
                       std::function<void(bool, const std::string&, const QString&)> cb);

    rp::dashboard::ApiLink api_{this};

    StitchFormState state_;
    rp::dashboard::ContactSheetTriage triage_;
    std::vector<std::string> known_outputs_;
    std::optional<StitchJobRecord> active_job_;
    std::vector<StitchJobRecord> recent_jobs_;
    QTimer poll_timer_;
    bool syncing_{false};

    QListWidget* inputs_list_{nullptr};
    QLabel* member_banner_label_{nullptr};
    bool last_handoff_append_{false};
    QLineEdit* path_draft_edit_{nullptr};
    QComboBox* mode_combo_{nullptr};
    QSpinBox* spacing_spin_{nullptr};
    QComboBox* align_combo_{nullptr};
    QSpinBox* gif_ms_spin_{nullptr};
    QSpinBox* grid_rows_spin_{nullptr};
    QSpinBox* grid_cols_spin_{nullptr};
    QComboBox* pan_engine_combo_{nullptr};
    QComboBox* pan_mode_combo_{nullptr};
    QLineEdit* out_dir_edit_{nullptr};
    QLineEdit* stem_edit_{nullptr};
    QComboBox* tier_combo_{nullptr};
    QCheckBox* catalog_check_{nullptr};
    QLabel* planned_label_{nullptr};
    QLabel* error_label_{nullptr};
    rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
    int in_flight_ = 0;
    QLabel* result_label_{nullptr};
    QLabel* preview_label_{nullptr};
    QLabel* sidecar_label_{nullptr};
    QListWidget* recent_list_{nullptr};
    QPushButton* submit_btn_{nullptr};
    QPushButton* cancel_btn_{nullptr};
    QPushButton* workspace_btn_{nullptr};
    QPushButton* inspect_btn_{nullptr};
    QPushButton* copy_out_btn_{nullptr};
    QListWidget* triage_list_{nullptr};
    QLabel* triage_label_{nullptr};
    QPushButton* triage_btn_{nullptr};
    QPushButton* drop_btn_{nullptr};
    QPushButton* split_btn_{nullptr};
    QPushButton* pin_btn_{nullptr};
    int pin_first_frame_{-1};
};

class StitchScreen : public rp::dashboard::Screen {
  public:
    rp::dashboard::ScreenDescriptor descriptor() const override;
    QWidget* widget() override;
    void attach(const rp::dashboard::ScreenContext& ctx) override;
    void on_activated(const rp::dashboard::NavigationRequest& req) override;
    void on_deactivated() override;
    std::vector<rp::dashboard::ScreenCommand> commands() override;
    std::vector<rp::dashboard::ShortcutHint> shortcuts() const override;

  private:
    StitchWidget* widget_{nullptr};
    rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::stitch
