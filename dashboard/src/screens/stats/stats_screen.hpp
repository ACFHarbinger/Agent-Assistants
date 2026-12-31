#pragma once

// Qt 6 Widgets Stats screen (#230) with integrated HITL Colour Study (#648):
// Tab 0: Colour Study (blind-by-eye palette recreation, manual HSV/RGB mixer,
//        side-by-side target reveal with CIE76/OKLab delta-E & eye-bias diagnostics)
// Tab 1: Telemetry (GET /stats report cards/tables and POST /stats/ingest)

#include <QComboBox>
#include <QImage>
#include <QLabel>
#include <QLineEdit>
#include <QPushButton>
#include <QSlider>
#include <QSpinBox>
#include <QSplitter>
#include <QTabWidget>
#include <QTableWidget>
#include <QVBoxLayout>
#include <QWidget>

#include <string>
#include <vector>

#include "stats_model.hpp"
#include "ui/frame/screen_status_strip.hpp"

#include "core/screen.h"

namespace rp::dashboard {
class ApiClient;
}

namespace rp::dashboard::stats {

class ReferencePreviewWidget : public QWidget {
  Q_OBJECT

 public:
  explicit ReferencePreviewWidget(QWidget* parent = nullptr);

  void set_study_pack(const ColourStudyPack& pack);
  void set_custom_image(const QImage& image);
  bool has_custom_image() const { return has_custom_image_; }

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 protected:
  void paintEvent(QPaintEvent* event) override;

 private:
  void paint_courtyard(QPainter& p, const QRectF& area) const;
  void paint_archway(QPainter& p, const QRectF& area) const;
  void paint_ridge(QPainter& p, const QRectF& area) const;
  void paint_drapery(QPainter& p, const QRectF& area) const;
  void paint_tidepool(QPainter& p, const QRectF& area) const;

  std::string scene_kind_ = "courtyard";
  std::vector<RgbColor> scene_colors_;
  QImage custom_image_;
  bool has_custom_image_ = false;
};

class SwatchRackWidget : public QWidget {
  Q_OBJECT

 public:
  explicit SwatchRackWidget(QWidget* parent = nullptr);

  void set_state(const std::vector<RgbColor>& user_swatches,
                 const std::vector<std::string>& roles,
                 int active_index,
                 bool locked);
  int active_index() const { return active_index_; }

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 signals:
  void slot_selected(int index);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;

 private:
  QRectF card_rect(int index, int count) const;

  std::vector<RgbColor> user_swatches_;
  std::vector<std::string> roles_;
  int active_index_ = 0;
  bool locked_ = false;
};

class ComparisonRevealWidget : public QWidget {
  Q_OBJECT

 public:
  explicit ComparisonRevealWidget(QWidget* parent = nullptr);

  void set_locked_state(bool locked, const std::optional<StudyEvaluation>& eval);

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 protected:
  void paintEvent(QPaintEvent* event) override;

 private:
  bool locked_ = false;
  std::optional<StudyEvaluation> eval_;
};

class ColourStudyPanel : public QWidget {
  Q_OBJECT

 public:
  explicit ColourStudyPanel(QWidget* parent = nullptr);

  const ColourStudySession& session() const { return session_; }
  int active_slot() const { return active_slot_; }

  void select_pack(int pack_index);
  bool load_image_file(const QString& file_path);
  bool load_image_from_qimage(const QImage& image, const QString& title);
  void select_slot(int index);
  void set_active_hsv(int h, int s, int v);
  void set_active_rgb(int r, int g, int b);
  void reset_active_slot();
  void lock_study();
  void reset_round();

  QComboBox* study_combo() const { return study_combo_; }
  QPushButton* load_image_button() const { return load_image_btn_; }
  QPushButton* lock_button() const { return lock_btn_; }
  QPushButton* reset_button() const { return reset_btn_; }
  QLabel* status_chip() const { return status_chip_; }
  QLabel* active_readout_label() const { return active_readout_; }
  QTableWidget* history_table() const { return history_table_; }
  ReferencePreviewWidget* preview_widget() const { return preview_widget_; }
  SwatchRackWidget* swatch_rack() const { return swatch_rack_; }
  ComparisonRevealWidget* comparison_widget() const { return comparison_widget_; }

 private:
  void build_ui();
  void sync_sliders_from_active_swatch();
  void refresh_view();
  void refresh_history_table();
  void apply_user_rgb_to_active(RgbColor rgb);
  void on_hsv_changed();
  void on_rgb_changed();
  void open_image_dialog();

  ColourStudySession session_;
  int active_slot_ = 0;

  QComboBox* study_combo_ = nullptr;
  QPushButton* load_image_btn_ = nullptr;
  QLabel* status_chip_ = nullptr;
  QPushButton* lock_btn_ = nullptr;
  QPushButton* reset_btn_ = nullptr;

  QLabel* subtitle_label_ = nullptr;
  ReferencePreviewWidget* preview_widget_ = nullptr;
  QLabel* history_summary_ = nullptr;
  QTableWidget* history_table_ = nullptr;

  SwatchRackWidget* swatch_rack_ = nullptr;
  QLabel* active_readout_ = nullptr;
  QPushButton* reset_slot_btn_ = nullptr;

  QSlider* h_slider_ = nullptr;
  QSlider* s_slider_ = nullptr;
  QSlider* v_slider_ = nullptr;
  QSpinBox* h_spin_ = nullptr;
  QSpinBox* s_spin_ = nullptr;
  QSpinBox* v_spin_ = nullptr;

  QSlider* r_slider_ = nullptr;
  QSlider* g_slider_ = nullptr;
  QSlider* b_slider_ = nullptr;
  QSpinBox* r_spin_ = nullptr;
  QSpinBox* g_spin_ = nullptr;
  QSpinBox* b_spin_ = nullptr;

  ComparisonRevealWidget* comparison_widget_ = nullptr;
};

class StatsWidget : public QWidget {
  Q_OBJECT

 public:
  explicit StatsWidget(QWidget* parent = nullptr);

  void set_api(ApiClient* api);
  void reload();
  // Applies a pre-parsed report directly (offline tests / smoke).
  void set_report(const StatsReport& report);
  const StatsReport& report() const { return report_; }

  QTabWidget* tabs() const { return tabs_; }
  ColourStudyPanel* colour_study() const { return colour_study_; }

 private:
  void build_ui();
  QWidget* build_telemetry_tab();
  void render();

  ApiClient* api_ = nullptr;
  StatsReport report_{};
  bool loaded_ = false;

  QTabWidget* tabs_ = nullptr;
  ColourStudyPanel* colour_study_ = nullptr;

  QLabel* summary_ = nullptr;
  QLabel* error_label_ = nullptr;
  QTableWidget* cards_table_ = nullptr;
  QTableWidget* bands_table_ = nullptr;
  QTableWidget* encounters_table_ = nullptr;
  QLineEdit* ingest_text_ = nullptr;
  QLineEdit* ingest_path_ = nullptr;
  QLabel* ingest_message_ = nullptr;
  rp::dashboard::common::ScreenStatusStrip* status_strip_ = nullptr;
  int in_flight_ = 0;
};

class StatsScreen : public rp::dashboard::Screen {
 public:
  explicit StatsScreen(QWidget* parent = nullptr);

  rp::dashboard::ScreenDescriptor descriptor() const override;
  QWidget* widget() override { return widget_; }
  void attach(const rp::dashboard::ScreenContext& ctx) override;
  void on_activated(const rp::dashboard::NavigationRequest& request) override;

 private:
  StatsWidget* widget_ = nullptr;
  rp::dashboard::ScreenContext ctx_{};
};

}  // namespace rp::dashboard::stats
