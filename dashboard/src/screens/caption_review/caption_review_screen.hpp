#pragma once

#include <QWidget>

#include "caption_review_model.hpp"
#include "core/screen.h"
#include "net/api_link.hpp"

class QComboBox;
class QLabel;
class QListWidget;
class QPlainTextEdit;
class QProgressBar;
class QPushButton;
class QVBoxLayout;

namespace rp::dashboard::caption_review {

class MemberGallery;

class CaptionReviewWidget : public QWidget {
    Q_OBJECT

  public:
    explicit CaptionReviewWidget(QWidget* parent = nullptr);
    void set_api_client(ApiClient* api);
    void activate(const QString& bundle = {});
    bool dirty() const;
    bool confirm_discard();

  private:
    void build_brief(QVBoxLayout* layout);
    void build_workspace(QVBoxLayout* layout);
    void bind_actions();
    QString bundle_id() const;
    void discover(const QString& requested);
    void request_review(const QString& bundle, bool save);
    void receive(const ApiResponse& response, const QString& bundle, bool save);
    void set_busy(bool busy);
    void status(const QString& message, const char* tone = "secondary");
    void rebuild_groups(const QString& keep_file);
    void apply_filter(int preferred);
    void navigate(int direction);
    void select_group(int row);
    void select_member();
    void update_row(int row);
    void update_summary();
    void update_override();
    void decide(bool approve);
    Group* group();

    ApiLink api_{this};
    Review original_;
    Review review_;
    bool busy_ = false;
    bool saving_ = false;

    QComboBox* bundles_ = nullptr;
    QPushButton* reload_ = nullptr;
    QPushButton* save_ = nullptr;
    QLabel* dirty_ = nullptr;
    QLabel* progress_ = nullptr;
    QProgressBar* bar_ = nullptr;
    QWidget* content_ = nullptr;
    QPlainTextEdit* brief_ = nullptr;
    QLabel* brief_state_ = nullptr;
    QPushButton* approve_brief_ = nullptr;
    QPushButton* revise_brief_ = nullptr;
    QComboBox* filter_ = nullptr;
    QListWidget* groups_ = nullptr;
    QWidget* detail_ = nullptr;
    QLabel* empty_ = nullptr;
    QLabel* heading_ = nullptr;
    QLabel* state_ = nullptr;
    QPushButton* approve_ = nullptr;
    QPushButton* revise_ = nullptr;
    QPushButton* reset_ = nullptr;
    QPlainTextEdit* shared_ = nullptr;
    QLabel* tokens_ = nullptr;
    MemberGallery* gallery_ = nullptr;
    QComboBox* member_ = nullptr;
    QPushButton* clear_ = nullptr;
    QPlainTextEdit* override_ = nullptr;
    QLabel* override_tokens_ = nullptr;
    QLabel* status_ = nullptr;
};

class CaptionReviewScreen final : public Screen {
  public:
    explicit CaptionReviewScreen(QWidget* parent = nullptr) : parent_(parent) {}
    ScreenDescriptor descriptor() const override;
    CaptionReviewWidget* widget() override;
    void attach(const ScreenContext& ctx) override;
    void on_activated(const NavigationRequest& request) override;
    bool can_close() override;
    std::vector<ShortcutHint> shortcuts() const override;
    // Keep private caption drafts out of the shell's generic widget serialization.
    bool uses_custom_session_state() const override { return true; }

  private:
    QWidget* parent_;
    CaptionReviewWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::caption_review
