#pragma once

#include <QLabel>
#include <QSlider>
#include <QWidget>

#include <string>
#include <vector>

#include "core/screen.h"
#include "screens/stage_cursor/stage_cursor_model.hpp"

namespace rp::dashboard::stage_cursor {

class StageCursorView : public QWidget {
  Q_OBJECT

 public:
  StageCursorView(std::string run_id, std::string view_id, QWidget* parent = nullptr);
  ~StageCursorView() override;

  void set_manifest(const StageManifest& manifest, const std::vector<double>& samples);
  void apply_cursor(double t_ms);
  const std::string& view_id() const { return view_id_; }
  const std::string& view_mode() const { return overlay_mode_; }
  QString status_text() const;

 private:
  void rebuild();

  std::string run_id_;
  std::string view_id_;
  StageManifest manifest_{};
  std::vector<double> samples_;
  std::string overlay_mode_ = "separate";
  double cursor_ms_ = 0.0;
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

  void load_demo_run();
  void move_cursor(double t_ms);
  StageCursorView* left_view() { return left_; }
  StageCursorView* right_view() { return right_; }
  double cursor_ms() const { return cursor_ms_; }

 private:
  StageManifest manifest_{};
  std::vector<double> samples_;
  double cursor_ms_ = 0.0;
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

  StageCursorWidget* stage_widget() { return widget_; }

 private:
  StageCursorWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::stage_cursor
