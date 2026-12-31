#pragma once

// Daily sketch (#655): Cross draws to today's prompt and saves his own PNG.
// Agents may show the prompt and the timer. They never fill the gallery.

#include <QByteArray>
#include <QImage>
#include <QLabel>
#include <QListWidget>
#include <QPushButton>
#include <QTimer>
#include <QVBoxLayout>
#include <QWidget>

#include "core/screen.h"
#include "daily_sketch_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::daily_sketch {

class DailySketchCanvas : public QWidget {
  Q_OBJECT

 public:
  explicit DailySketchCanvas(QWidget* parent = nullptr);

  QByteArray png_bytes() const;
  void clear_canvas();
  bool load_png(const QByteArray& png);
  bool has_ink() const { return has_ink_; }
  QSize sizeHint() const override { return {480, 320}; }

 protected:
  void paintEvent(QPaintEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void mouseReleaseEvent(QMouseEvent* event) override;

 private:
  void stroke_to(const QPoint& point);

  QImage image_;
  QPoint last_;
  bool drawing_ = false;
  bool has_ink_ = false;
};

class DailySketchWidget : public QWidget {
  Q_OBJECT

 public:
  explicit DailySketchWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  void set_store(const Store& store);
  const Store& store() const { return store_; }

  QLabel* prompt_label() const { return prompt_; }
  QLabel* timer_label() const { return timer_; }
  QListWidget* gallery_list() const { return gallery_; }
  DailySketchCanvas* canvas() const { return canvas_; }
  QPushButton* save_button() const { return save_btn_; }
  void start_timer();
  void tick_timer();

 private:
  void build_ui();
  void render();
  void save_drawing();
  void open_png();
  void show_gallery_item();
  void apply_reply(const std::string& json, const char* fail_prefix);

  ApiClient* api_ = nullptr;
  Store store_{};
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  int in_flight_ = 0;
  bool loaded_ = false;
  int64_t remaining_ = 0;
  QTimer* clock_ = nullptr;

  QLabel* notice_ = nullptr;
  QLabel* error_label_ = nullptr;
  QLabel* prompt_ = nullptr;
  QLabel* timer_ = nullptr;
  QLabel* form_message_ = nullptr;
  DailySketchCanvas* canvas_ = nullptr;
  QPushButton* save_btn_ = nullptr;
  QListWidget* gallery_ = nullptr;
};

class DailySketchScreen : public rp::dashboard::Screen {
 public:
  explicit DailySketchScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  DailySketchWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::daily_sketch
