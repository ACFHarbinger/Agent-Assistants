#pragma once

// HITL-DASH hints, not solutions (#657): Cross marks an item, writes the
// fix, and may request a hint. Agents never patch his attempt.

#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>

#include "core/screen.h"
#include "hints_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::hints {

class HintsWidget : public QWidget {
  Q_OBJECT

 public:
  explicit HintsWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  void set_store(const Store& store);
  const Store& store() const { return store_; }

  QLineEdit* item_id_edit() const { return item_id_; }
  QLineEdit* item_title_edit() const { return item_title_; }
  QPlainTextEdit* attempt_edit() const { return attempt_; }
  QLabel* hint_label() const { return hint_label_; }
  QTableWidget* review_table() const { return review_table_; }
  QPushButton* request_hint_button() const { return request_hint_btn_; }

 private:
  void build_ui();
  void render();
  void mark_item();
  void submit_attempt();
  void request_hint();
  void request_review();
  void reject_attempt();
  void apply_reply(const std::string& json, const char* fail_prefix);
  const Item* current_item() const;

  ApiClient* api_ = nullptr;
  Store store_{};
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  int in_flight_ = 0;
  bool loaded_ = false;

  QLabel* notice_ = nullptr;
  QLabel* error_label_ = nullptr;
  QLabel* form_message_ = nullptr;
  QLabel* hint_label_ = nullptr;
  QLineEdit* item_id_ = nullptr;
  QLineEdit* item_title_ = nullptr;
  QPlainTextEdit* attempt_ = nullptr;
  QPushButton* request_hint_btn_ = nullptr;
  QTableWidget* items_table_ = nullptr;
  QTableWidget* review_table_ = nullptr;
};

class HintsScreen : public rp::dashboard::Screen {
 public:
  explicit HintsScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  HintsWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::hints
