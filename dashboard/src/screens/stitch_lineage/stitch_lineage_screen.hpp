#pragma once

// Read-only stitch edit history and output lineage (#454).
// Lists records for a chosen output. Never submits an edit.

#include <QComboBox>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>

#include "core/screen.h"
#include "stitch_lineage_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::stitch_lineage {

class StitchLineageWidget : public QWidget {
  Q_OBJECT

 public:
  explicit StitchLineageWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  void load_path(const QString& path);
  void set_store(const Store& store);
  const Store& store() const { return store_; }

  QLineEdit* path_edit() const { return path_edit_; }
  QComboBox* output_combo() const { return output_combo_; }
  QTableWidget* history_table() const { return history_table_; }
  QTableWidget* frames_table() const { return frames_table_; }
  QLabel* missing_label() const { return missing_label_; }

 private:
  void build_ui();
  void render();
  void apply_reply(const std::string& json, const char* fail_prefix);
  void request(const QString& api_path);

  ApiClient* api_ = nullptr;
  Store store_{};
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  int in_flight_ = 0;
  bool loaded_ = false;

  QLabel* notice_ = nullptr;
  QLabel* error_label_ = nullptr;
  QLabel* missing_label_ = nullptr;
  QLabel* lineage_summary_ = nullptr;
  QComboBox* output_combo_ = nullptr;
  QLineEdit* path_edit_ = nullptr;
  QTableWidget* history_table_ = nullptr;
  QTableWidget* frames_table_ = nullptr;
};

class StitchLineageScreen : public rp::dashboard::Screen {
 public:
  explicit StitchLineageScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  StitchLineageWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::stitch_lineage
