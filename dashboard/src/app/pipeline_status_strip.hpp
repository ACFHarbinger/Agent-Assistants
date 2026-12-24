#pragma once

// Compact non-blocking global strip showing active /jobs/pipeline progress across tabs
// and cancelling jobs via POST /jobs/pipeline/{id}/cancel on the existing supervisor (#600).
// Leaves JobsScreen dedicated to /jobs.

#include <QFrame>
#include <QString>

#include <string>
#include <vector>

class QComboBox;
class QLabel;
class QProgressBar;
class QPushButton;

namespace rp::dashboard {

class ApiClient;

struct ActivePipelineJob {
    std::string id;
    std::string kind;
    std::string state;
    double progress{-1.0};  // 0..1 when known, <0 when indeterminate
    std::string status_text;
};

// Pure parser for GET /jobs/pipeline JSON replies (extracts non-terminal jobs).
std::vector<ActivePipelineJob> parse_active_pipeline_jobs(const std::string& raw_body);

class PipelineStatusStrip : public QFrame {
    Q_OBJECT

  public:
    explicit PipelineStatusStrip(QWidget* parent = nullptr);

    void set_api_client(ApiClient* api) { api_ = api; }
    void refresh();
    void apply_pipeline_jobs_json(const std::string& raw_body);

    const std::vector<ActivePipelineJob>& active_jobs() const { return active_jobs_; }
    QString summary_text() const;
    std::string selected_job_id() const;
    QPushButton* cancel_button() const { return cancel_btn_; }
    void trigger_cancel_selected();

  signals:
    void cancel_requested(const QString& job_id);
    void jobs_changed(int active_count);

  private:
    void rebuild_ui();
    void cancel_job_http(const std::string& job_id);

    ApiClient* api_{nullptr};
    std::vector<ActivePipelineJob> active_jobs_;
    bool poll_in_flight_{false};

    QLabel* summary_label_{nullptr};
    QComboBox* job_combo_{nullptr};
    QProgressBar* progress_bar_{nullptr};
    QPushButton* cancel_btn_{nullptr};
};

}  // namespace rp::dashboard
