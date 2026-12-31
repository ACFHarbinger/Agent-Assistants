#pragma once

#include "curate_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include <QWidget>
#include <QCache>
#include <QPixmap>
#include <QSet>

#include <map>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include "core/screen.h"

#include "net/api_link.hpp"

class QCheckBox;
class QComboBox;
class QGroupBox;
class QLabel;
class QLineEdit;
class QListWidget;
class QPlainTextEdit;
class QPushButton;
class QSpinBox;
class QTabWidget;
class QTableWidget;
class QTextEdit;

namespace rp::dashboard::curate {

// "a, b" as the tags field and the server's tag list both spell it.
std::vector<std::string> split_tags(const QString& raw);

// Typed but unsaved Inspector fields of one image, and the bytes they were typed for.
struct ImageDraft {
    std::string sha256;
    std::optional<QString> caption, tags;
    std::optional<int> rating;
    bool empty() const { return !caption && !tags && !rating; }
};

// The image the Inspector fields belong to, and what they were filled with.
struct EditedImage {
    std::string set, image, sha256;
    Bucket bucket = Bucket::Inbox;
    QString caption, tags;
    int rating = 3;
};

class CurateWidget : public QWidget {
    Q_OBJECT

  public:
    explicit CurateWidget(QWidget* parent = nullptr);

    void set_api_client(rp::dashboard::ApiClient* api) { api_.use(api); }

    void refresh_all();
    void upload_png_file(const QString& local_path);
    void apply_sets_json(const std::string& body);
    void apply_art_set_json(const std::string& body);
    void apply_warnings_json(const std::string& body);
    void apply_diversity_json(const std::string& body);
    void apply_catalog_images_json(const std::string& body);

    const std::vector<SetSummary>& sets() const { return sets_; }
    const std::optional<ArtSet>& current_set() const { return current_set_; }
    const std::string& open_set_id() const { return open_set_; }
    const std::vector<CatalogImage>& catalog_images() const { return catalog_images_; }
    QTabWidget* mode_tabs() { return tabs_; }

  signals:
    void status_message(const QString& msg);

  private:
    friend class CurateScreen;
    QCache<QString, QPixmap> previews_{48};
    std::function<void(const NavigationRequest&)> navigate_;
    unsigned detail_epoch_ = 0, preview_epoch_ = 0, sets_epoch_ = 0, catalog_epoch_ = 0;

  private slots:
    void on_create_set();
    void on_set_selected();
    void on_upload_png();
    void on_image_selected();
    void on_save_caption();
    void on_save_tags();
    void on_save_rating();
    void on_move_bucket(int bucket_idx);
    void on_check_warnings();
    void on_check_diversity();
    void on_promote_set();
    void on_refresh_catalog();
    void fetch_catalog_page(const std::string& state_filter, const std::string& cursor, int pages,
                            unsigned epoch);
    void on_adult_review(const QString& state);
    void on_export_dataset();

  private:
    void build_ui();
    void rebuild_sets_list();
    void rebuild_images_list();
    void rebuild_catalog_table();
    void load_set_detail(const std::string& set_id);
    void reload_if_open(const std::string& set_id);
    void load_image_preview(const SetImage& img);
    // Place and drafts across reloads (curate_screen_drafts.cpp).
    void stash_draft();
    bool settle_drafts();
    void drop_missing_sets();
    QWidget* build_set_aside_box(QWidget* parent);
    void set_aside(const ImageDraft& draft, const QString& reason);
    int row_to_select(const std::vector<SetImage>& old_images, int old_row) const;
    QString row_text(int row) const;
    void show_selected_image();
    // The Editor saved over the bytes `before`. Given again for a later version, this does nothing.
    void expect_new_bytes(const std::string& set_id, const std::string& image, const std::string& edit);
    void set_status(const QString& msg);
    std::optional<SetImage> selected_image() const;
    void post_json_str(const std::string& path, const std::string& json_body,
                       std::function<void(bool, const std::string&, const QString&)> cb);
    void get_raw(const std::string& path,
                 std::function<void(bool, const QByteArray&, const QString&)> cb);

    rp::dashboard::ApiLink api_{this};

    std::vector<SetSummary> sets_;
    std::optional<ArtSet> current_set_;
    std::vector<SetImage> visible_images_;
    BucketFilter listed_filter_ = BucketFilter::All;  // the filter visible_images_ was made with
    std::string open_set_;  // the set last opened; current_set_ until its reply arrives
    std::string last_edit_;  // number of the last Editor edit this screen was told of
    using DraftKey = std::pair<std::string, std::string>;  // set id, image name
    std::map<DraftKey, ImageDraft> drafts_;
    std::optional<EditedImage> editing_;
    QSet<QString> previews_loading_;  // digests of the previews on their way
    std::vector<SetWarning> warnings_;
    std::optional<DiversitySpread> diversity_;
    std::vector<CatalogImage> catalog_images_;
    DashboardRole role_{DashboardRole::Partner};

    QTabWidget* tabs_{nullptr};

    // Art sets tab
    QLineEdit* new_set_name_{nullptr};
    QListWidget* sets_list_{nullptr};
    QComboBox* bucket_filter_combo_{nullptr};
    QListWidget* images_list_{nullptr};
    QLabel* preview_label_{nullptr};
    QLabel* image_meta_label_{nullptr};
    QTextEdit* caption_edit_{nullptr};
    QLineEdit* tags_edit_{nullptr};
    QSpinBox* rating_spin_{nullptr};
    QGroupBox* set_aside_box_{nullptr};
    QPlainTextEdit* set_aside_text_{nullptr};
    QCheckBox* promote_adult_check_{nullptr};
    QLabel* analysis_label_{nullptr};
    QLabel* status_label_{nullptr};
    rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;

    // Catalog curate tab
    QLabel* role_label_{nullptr};
    QComboBox* catalog_state_combo_{nullptr};
    QTableWidget* catalog_table_{nullptr};
    QLineEdit* export_name_edit_{nullptr};
    QLineEdit* trigger_edit_{nullptr};
    QLabel* trigger_preview_label_{nullptr};
    QComboBox* purpose_combo_{nullptr};
    QCheckBox* export_adult_check_{nullptr};
    QLabel* catalog_status_label_{nullptr};
};

class CurateScreen : public rp::dashboard::Screen {
  public:
    explicit CurateScreen(QWidget* parent = nullptr);

    rp::dashboard::ScreenDescriptor descriptor() const override;
    QWidget* widget() override;
    void attach(const rp::dashboard::ScreenContext& ctx) override;
    void on_activated(const rp::dashboard::NavigationRequest& request) override;
    void on_deactivated() override;

    CurateWidget* curate_widget() { return widget_; }

  private:
    QWidget* parent_{nullptr};
    CurateWidget* widget_{nullptr};
    rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::curate
