#pragma once

#include <QByteArray>
#include <QComboBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPointer>
#include <QPushButton>
#include <QSlider>
#include <QWidget>

#include <cstdint>
#include <map>
#include <string>
#include <vector>

#include "core/screen.h"
#include "screens/stage_cursor/stage_cursor_model.hpp"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::stage_cursor {

class StageCursorView : public QWidget {
  Q_OBJECT

 public:
  StageCursorView(std::string run_id, std::string view_id, QWidget* parent = nullptr);
  ~StageCursorView() override;

  void set_run_id(const std::string& run_id);
  void set_manifest(const StageManifest& manifest, const std::vector<double>& samples);
  void set_stage_images(const QImage& left, const QImage& right);
  void apply_cursor(double t_ms);
  const std::string& view_id() const { return view_id_; }
  const std::string& view_mode() const { return overlay_mode_; }
  bool overlay_drawn() const { return overlay_drawn_; }
  QString status_text() const;

 private:
  friend class StageCursorWidget;
  void show_pair(int first, const QImage& left, const QImage& right);
  void rebuild();

  int first_stage_ = 0;
  std::string run_id_;
  std::string view_id_;
  StageManifest manifest_{};
  std::vector<double> samples_;
  std::string overlay_mode_ = "separate";
  bool overlay_drawn_ = false;
  double cursor_ms_ = 0.0;
  QImage left_image_;
  QImage right_image_;
  QLabel* mode_label_ = nullptr;
  QLabel* overlay_pane_ = nullptr;
  QLabel* left_pane_ = nullptr;
  QLabel* right_pane_ = nullptr;
  QLabel* marks_label_ = nullptr;
  QLabel* cursor_label_ = nullptr;
};

class StageCursorWidget : public QWidget {
  Q_OBJECT

 public:
  explicit StageCursorWidget(QWidget* parent = nullptr);
  ~StageCursorWidget() override;

  void set_api(rp::dashboard::ApiClient* api);
  void load_demo_run();
  bool load_manifest_json(const std::string& body);
  void load_live_run(const std::string& run_id);
  void refresh_run_list();
  void set_stage_image_bytes(int index, const QByteArray& bytes);
  void move_cursor(double t_ms);
  void sync_from_store();
  StageCursorView* left_view() { return left_; }
  StageCursorView* right_view() { return right_; }
  double cursor_ms() const { return cursor_ms_; }
  const std::string& run_id() const { return manifest_.run_id; }
  QString load_status() const;

 private:
  void apply_manifest(const StageManifest& manifest, const std::vector<double>& samples);
  void apply_decoded_images();
  void fetch_previews();
  void paint_demo_images();

  QPointer<rp::dashboard::ApiClient> api_;
  std::uint64_t manifest_request_ = 0;
  std::uint64_t preview_generation_ = 0;
  bool live_ = false;
  int first_stage_ = 0;
  double slider_unit_ms_ = 1.0;
  StageManifest manifest_{};
  std::vector<double> samples_;
  std::map<int, QImage> images_;
  double cursor_ms_ = 0.0;
  QComboBox* run_combo_ = nullptr;
  QLineEdit* run_edit_ = nullptr;
  QPushButton* load_button_ = nullptr;
  QLabel* load_label_ = nullptr;
  QSlider* slider_ = nullptr;
  StageCursorView* left_ = nullptr;
  StageCursorView* right_ = nullptr;
};

class StageCursorScreen : public rp::dashboard::Screen {
 public:
  explicit StageCursorScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

  StageCursorWidget* stage_widget() { return widget_; }

 private:
  StageCursorWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::stage_cursor
