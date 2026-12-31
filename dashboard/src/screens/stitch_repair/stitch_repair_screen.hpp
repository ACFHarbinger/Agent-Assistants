#pragma once

#include "core/screen.h"
#include "stitch_repair_model.hpp"

#include <QImage>
#include <QWidget>

class QComboBox;
class QLabel;
class QLineEdit;
class QPushButton;
class QSpinBox;

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::stitch_repair {

class StitchRepairCanvas;

class StitchRepairWidget : public QWidget {
  Q_OBJECT

 public:
  explicit StitchRepairWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  bool load_pair_files(const QString& original, const QString& repair);
  void load_pair_images(const QImage& original, const QImage& repair);
  bool save_to(const QString& path, QString* error = nullptr);
  bool load_from(const QString& path, QString* error = nullptr);
  QString measure_text() const;
  const RepairDoc& doc() const;
  StitchRepairCanvas* canvas() const { return canvas_; }

 private:
  void build_ui();
  void refresh_measure();
  void refresh_loupe(int x, int y);

  ApiClient* api_ = nullptr;
  StitchRepairCanvas* canvas_ = nullptr;
  QLineEdit* original_edit_ = nullptr;
  QLineEdit* repair_edit_ = nullptr;
  QLineEdit* save_edit_ = nullptr;
  QComboBox* mode_box_ = nullptr;
  QComboBox* tool_box_ = nullptr;
  QSpinBox* brush_spin_ = nullptr;
  QSpinBox* swipe_spin_ = nullptr;
  QLabel* measure_label_ = nullptr;
  QLabel* loupe_label_ = nullptr;
  QLabel* status_label_ = nullptr;
};

class StitchRepairScreen : public rp::dashboard::Screen {
 public:
  explicit StitchRepairScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  StitchRepairWidget* widget_ = nullptr;
};

}  // namespace rp::dashboard::stitch_repair
