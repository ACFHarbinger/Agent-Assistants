#pragma once

#include "core/screen.h"
#include "paintover_model.hpp"

#include <QImage>
#include <QWidget>

class QLabel;
class QLineEdit;
class QListWidget;
class QPushButton;
class QSpinBox;

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::paintover {

class PaintoverCanvas;

class PaintoverWidget : public QWidget {
  Q_OBJECT

 public:
  explicit PaintoverWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  bool open_still_file(const QString& path);
  void open_still_image(const QImage& still, const QString& path = {});
  bool save_to(const QString& path, QString* error = nullptr);
  bool load_from(const QString& path, QString* error = nullptr);
  bool request_auto_fix(QString* error = nullptr);
  QString measure_text() const;
  const PaintDoc& doc() const;
  PaintoverCanvas* canvas() const { return canvas_; }
  QPushButton* auto_fix_button() const { return auto_fix_btn_; }

 private:
  void build_ui();
  void refresh_layers();
  void refresh_measure();

  ApiClient* api_ = nullptr;
  PaintoverCanvas* canvas_ = nullptr;
  QLineEdit* still_edit_ = nullptr;
  QLineEdit* save_edit_ = nullptr;
  QListWidget* layers_list_ = nullptr;
  QSpinBox* brush_spin_ = nullptr;
  QPushButton* auto_fix_btn_ = nullptr;
  QLabel* measure_label_ = nullptr;
  QLabel* status_label_ = nullptr;
};

class PaintoverScreen : public rp::dashboard::Screen {
 public:
  explicit PaintoverScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  PaintoverWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::paintover
