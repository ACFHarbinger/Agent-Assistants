#pragma once

#include "dataset_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include <QWidget>

#include <cstdint>
#include <memory>
#include <string>

#include "core/screen.h"

#include "net/api_link.hpp"

class QLabel;
class QLineEdit;
class QTableWidget;

namespace rp::dashboard::dataset {

class DatasetWidget : public QWidget {
    Q_OBJECT

  public:
    explicit DatasetWidget(QWidget* parent = nullptr);

    void set_api_client(rp::dashboard::ApiClient* api) { api_.use(api); }

    void set_dataset_id(const std::string& dataset_id);
    std::string dataset_id() const;
    void refresh();
    // Begins a tracked stats request and returns its monotonic request sequence id (#599).
    uint64_t begin_stats_request(const std::string& requested_id);
    // Applies a response only if it matches the latest active request sequence and exact id.
    bool apply_stats_json_for_request(uint64_t req_seq,
                                      const std::string& requested_id,
                                      const std::string& body);
    bool apply_stats_json(const std::string& body);
    void show_import_notice(const QString& text);
    const CatalogStats& stats() const { return stats_; }
    bool has_stats() const { return has_stats_; }
    uint64_t active_request_seq() const { return active_request_seq_; }
    const std::string& active_requested_id() const { return active_requested_id_; }

  signals:
    void status_message(const QString& msg);

  private slots:
    void on_refresh_clicked();

  private:
    void build_ui();
    void render_stats();
    static void fill_count_table(QTableWidget* table,
                                 const std::vector<std::pair<std::string, long long>>& rows);
    static void fill_tag_table(QTableWidget* table, const std::vector<TagCount>& rows);

    rp::dashboard::ApiLink api_{this};

    CatalogStats stats_;
    bool has_stats_{false};
    uint64_t next_request_seq_{0};
    uint64_t active_request_seq_{0};
    std::string active_requested_id_;

    QLineEdit* dataset_edit_{nullptr};
    QLabel* scope_label_{nullptr};
    QLabel* pass_rate_banner_{nullptr};
    QLabel* allowlist_banner_{nullptr};
    QLabel* summary_label_{nullptr};
    QTableWidget* review_table_{nullptr};
    QTableWidget* tier_table_{nullptr};
    QTableWidget* media_table_{nullptr};
    QTableWidget* tags_table_{nullptr};
    QTableWidget* blockers_table_{nullptr};
    QTableWidget* skip_table_{nullptr};
    QLabel* status_label_{nullptr};
    rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
    int in_flight_ = 0;
};

class DatasetScreen : public rp::dashboard::Screen {
  public:
    explicit DatasetScreen(QWidget* parent = nullptr);

    rp::dashboard::ScreenDescriptor descriptor() const override;
    QWidget* widget() override;
    void attach(const rp::dashboard::ScreenContext& ctx) override;
    void on_activated(const rp::dashboard::NavigationRequest& request) override;
    void on_deactivated() override;

    DatasetWidget* dataset_widget() { return widget_; }

  private:
    QWidget* parent_{nullptr};
    DatasetWidget* widget_{nullptr};
    rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::dataset
