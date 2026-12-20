#pragma once

#include "queue_model.hpp"

#include <QWidget>

class QBoxLayout;
class QComboBox;
class QGroupBox;
class QLabel;
class QListWidget;
class QPushButton;
class QResizeEvent;
class QSpinBox;
class QTreeWidget;

namespace rp::dashboard::extract {

class ExtractQueuePanel : public QWidget {
    Q_OBJECT

  public:
    explicit ExtractQueuePanel(QWidget* parent = nullptr);

    ExtractQueueModel& model() { return model_; }
    const ExtractQueueModel& model() const { return model_; }

    void add_hold_item(const ExtractOptionsState& opts, HoldKind kind, int64_t duration_ms,
                       const std::string& created_at, const ExtractSettings& settings = {});
    void retarget_hold_out_dir(const std::string& new_out_dir);
    void sync_server_jobs_json(const std::string& json_text, double now_epoch_s = 0.0);
    void set_execution_mode(QueueExecutionMode mode, int parallel_workers = 2);
    void start_queue_execution();
    // Stops dispatching held items and cancels the jobs this queue run started.
    void cancel_queue_execution();
    // Called with the server job id of each held item this panel dispatched.
    void note_dispatched_job(const std::string& job_id);
    bool queue_running() const;
    // "done/total" for the current queue run; empty when no run was started.
    QString run_progress_text() const;
    bool side_by_side() const { return side_by_side_; }
    void refresh_ui();

    // The On Hold and In Process boxes sit side by side at or above this width.
    static constexpr int kSideBySideMinWidth = 720;

  signals:
    void start_hold_item_requested(const rp::dashboard::extract::HoldItem& item);
    void cancel_server_job_requested(const QString& job_id);
    void load_job_config_requested(const rp::dashboard::extract::ExtractOptionsState& opts);
    void view_job_frames_requested(const QString& job_id);
    void queue_state_changed();

  protected:
    void resizeEvent(QResizeEvent* event) override;

  private slots:
    void on_move_up();
    void on_move_down();
    void on_remove_hold();
    void on_clear_hold();
    void on_start_selected();
    void on_process_queue();
    void on_cancel_job();
    void on_load_job_config();
    void on_view_job_frames();
    void on_dismiss_job();
    void on_clear_finished();

  private:
    QString selected_hold_id() const;
    QString selected_job_id() const;
    void dispatch_queue_if_ready();
    void apply_box_direction();

    ExtractQueueModel model_;
    QComboBox* exec_mode_combo_{nullptr};
    QSpinBox* workers_spin_{nullptr};
    QListWidget* hold_list_{nullptr};
    QTreeWidget* jobs_tree_{nullptr};
    QLabel* summary_label_{nullptr};
    QBoxLayout* boxes_layout_{nullptr};
    QGroupBox* jobs_box_{nullptr};
    QPushButton* process_btn_{nullptr};
    struct RunJob {
        std::string id;
        bool seen{false};
        bool done{false};
    };
    std::vector<RunJob> run_jobs_;
    bool run_cancelled_{false};
    bool side_by_side_{false};
    bool queue_running_{false};
    bool updating_mode_{false};
};

}  // namespace rp::dashboard::extract
