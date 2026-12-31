#pragma once

// Hand-written lore editor (#649): Cross types atlas entries and manual links.
// The contradiction check only flags mismatches.

#include <QLabel>
#include <QLineEdit>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>

#include "core/screen.h"
#include "lore_editor_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::lore_editor {

class LoreEditorWidget : public QWidget {
  Q_OBJECT

 public:
  explicit LoreEditorWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  void set_store(const Store& store);
  const Store& store() const { return store_; }

  QLineEdit* entry_id_edit() const { return entry_id_; }
  QLineEdit* entry_title_edit() const { return entry_title_; }
  QPlainTextEdit* entry_body_edit() const { return entry_body_; }
  QLineEdit* link_from_edit() const { return link_from_; }
  QLineEdit* link_to_edit() const { return link_to_; }
  QLineEdit* link_relation_edit() const { return link_relation_; }
  QTableWidget* flags_table() const { return flags_table_; }

 private:
  void build_ui();
  void render();
  void save_entry();
  void save_link();
  void run_check();
  void apply_reply(const std::string& json, const char* fail_prefix);

  ApiClient* api_ = nullptr;
  Store store_{};
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  int in_flight_ = 0;
  bool loaded_ = false;

  QLabel* notice_ = nullptr;
  QLabel* error_label_ = nullptr;
  QLabel* form_message_ = nullptr;
  QLineEdit* entry_id_ = nullptr;
  QLineEdit* entry_title_ = nullptr;
  QPlainTextEdit* entry_body_ = nullptr;
  QLineEdit* link_from_ = nullptr;
  QLineEdit* link_to_ = nullptr;
  QLineEdit* link_relation_ = nullptr;
  QLineEdit* link_note_ = nullptr;
  QTableWidget* entries_table_ = nullptr;
  QTableWidget* links_table_ = nullptr;
  QTableWidget* flags_table_ = nullptr;
};

class LoreEditorScreen : public rp::dashboard::Screen {
 public:
  explicit LoreEditorScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  LoreEditorWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::lore_editor
