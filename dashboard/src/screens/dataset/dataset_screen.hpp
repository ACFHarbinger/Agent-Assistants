#pragma once

#include "dataset_aids.hpp"
#include "dataset_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include <QElapsedTimer>
#include <QWidget>

#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "core/screen.h"

#include "net/api_link.hpp"

class QLabel;
class QLineEdit;
class QPushButton;
class QTableWidget;
class QVBoxLayout;
class QWidget;

namespace rp::dashboard::dataset {

class DatasetWidget : public QWidget {
    Q_OBJECT

  public:
    explicit DatasetWidget(QWidget* parent = nullptr);

    void set_api_client(rp::dashboard::ApiClient* api) { api_.use(api); }
    void set_data_root(const std::string& data_root);

    void set_dataset_id(const std::string& dataset_id);
    std::string dataset_id() const;
    void set_set_id(const std::string& set_id);
    std::string set_id() const;
    void refresh();
    // Begins a tracked stats request and returns its monotonic request sequence id (#599).
    uint64_t begin_stats_request(const std::string& requested_id);
    // Applies a response only if it matches the latest active request sequence and exact id.
    bool apply_stats_json_for_request(uint64_t req_seq,
                                      const std::string& requested_id,
                                      const std::string& body);
    bool apply_stats_json(const std::string& body);
    bool apply_warnings_json(const std::string& body);
    void show_import_notice(const QString& text);
    const CatalogStats& stats() const { return stats_; }
    bool has_stats() const { return has_stats_; }
    uint64_t active_request_seq() const { return active_request_seq_; }
    const std::string& active_requested_id() const { return active_requested_id_; }

    const std::vector<FindingCard>& cards() const { return cards_; }
    const std::vector<std::string>& selected_images() const { return selected_images_; }
    bool note_field_change(const FieldChange& change);
    bool record_edit_verdict(EditVerdict verdict);
    void begin_review_timing(const std::string& asset);
    bool end_review_timing();
    std::string citation() const;
    std::string structural_hint() const { return structural_hint_; }
    int finding_card_count() const { return static_cast<int>(cards_.size()); }
    int finding_action_button_count() const;

  signals:
    void status_message(const QString& msg);

  private slots:
    void on_refresh_clicked();
    void on_load_findings_clicked();
    void on_note_change_clicked();

  private:
    void build_ui();
    void render_stats();
    void render_findings();
    void render_verdict_state();
    void load_findings();
    void flush_review_timer();
    static void fill_count_table(QTableWidget* table,
                                 const std::vector<std::pair<std::string, long long>>& rows);
    static void fill_tag_table(QTableWidget* table, const std::vector<TagCount>& rows);

    rp::dashboard::ApiLink api_{this};

    CatalogStats stats_;
    bool has_stats_{false};
    uint64_t next_request_seq_{0};
    uint64_t active_request_seq_{0};
    std::string active_requested_id_;
    std::string data_root_;
    std::vector<FindingCard> cards_;
    std::vector<std::string> selected_images_;
    std::optional<FieldChange> pending_change_;
    std::string structural_hint_;
    PassiveReviewTimer review_timer_;
    QElapsedTimer review_elapsed_;

    QLineEdit* dataset_edit_{nullptr};
    QLineEdit* set_edit_{nullptr};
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
    QWidget* findings_host_{nullptr};
    QVBoxLayout* findings_layout_{nullptr};
    QLabel* selection_label_{nullptr};
    QLineEdit* field_edit_{nullptr};
    QLineEdit* old_edit_{nullptr};
    QLineEdit* new_edit_{nullptr};
    QLineEdit* effect_edit_{nullptr};
    QPushButton* better_btn_{nullptr};
    QPushButton* same_btn_{nullptr};
    QPushButton* worse_btn_{nullptr};
    QPushButton* unsure_btn_{nullptr};
    QLabel* change_label_{nullptr};
    QLabel* hint_label_{nullptr};
    QLabel* citation_label_{nullptr};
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
