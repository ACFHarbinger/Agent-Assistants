#pragma once

// Pure Qt 6 QPainter live data views for Agent-Assistants Hub (Phase 4):
//   - RadialGaugeWidget: 270-degree arc ring meter with provenance pill.
//   - MirroredThroughputWidget: 24h mirrored agent throughput bar chart.
//   - DotMatrixHeatmapWidget: 24h x Agents dot-matrix activity heatmap.
//   - ActivityScrubberWidget: interactive timeline replay scrubber with window selector.
//
// Zero Qt WebEngine, zero network polling loops. Theme-aware via QPalette and
// ancestor "theme_id" property (core/theme.hpp) with optional accent override.

#include <QColor>
#include <QString>
#include <QWidget>

#include <array>
#include <cstdint>
#include <map>
#include <vector>

class QLabel;
class QPushButton;
class QTimer;

namespace rp::dashboard::ui {

enum class Provenance {
  Measured,
  Estimated,
  Unknown,
};

QString provenance_label(Provenance provenance);
QString provenance_property_value(Provenance provenance);

// ---------------------------------------------------------------------------- RadialGaugeWidget

class RadialGaugeWidget : public QWidget {
  Q_OBJECT

 public:
  explicit RadialGaugeWidget(QWidget* parent = nullptr);

  void set_value(double percent);
  void set_unknown(bool unknown);
  void set_label(const QString& label);
  void set_sublabel(const QString& sublabel);
  void set_value_text(const QString& text);
  void set_provenance(Provenance provenance);
  void set_accent_color(const QColor& color);

  double value() const { return value_; }
  bool is_unknown() const { return unknown_; }
  QString label() const { return label_; }
  QString sublabel() const { return sublabel_; }
  Provenance provenance() const { return provenance_; }

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 protected:
  void paintEvent(QPaintEvent* event) override;

 private:
  void update_tooltip();

  double value_ = 0.0;
  bool unknown_ = true;
  QString label_;
  QString sublabel_;
  QString value_text_;
  Provenance provenance_ = Provenance::Unknown;
  QColor accent_override_;
};

// ---------------------------------------------------------------------------- MirroredThroughputWidget

struct AgentThroughput {
  QString agent_id;
  QString display_name;
  int64_t provider_calls = 0;  // upward bar (MEASURED)
  int64_t lines_written = 0;   // downward bar (ESTIMATED)
  QColor accent;               // optional per-agent override
};

class MirroredThroughputWidget : public QWidget {
  Q_OBJECT

 public:
  explicit MirroredThroughputWidget(QWidget* parent = nullptr);

  void set_data(const std::vector<AgentThroughput>& rows);
  void set_window_label(const QString& window);
  void set_selected_agent(const QString& agent_id);
  void set_accent_color(const QColor& color);

  const std::vector<AgentThroughput>& data() const { return rows_; }
  QString window_label() const { return window_label_; }
  QString selected_agent() const { return selected_agent_; }

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 signals:
  void agent_clicked(const QString& agent_id);
  void agent_filter_requested(const QString& agent_id);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void leaveEvent(QEvent* event) override;

 private:
  int hit_test_column(const QPoint& pos) const;
  QRectF plot_rect() const;

  std::vector<AgentThroughput> rows_;
  QString window_label_ = QStringLiteral("24h");
  QString selected_agent_;
  int hovered_index_ = -1;
  QColor accent_override_;
};

// ---------------------------------------------------------------------------- DotMatrixHeatmapWidget

struct HeatmapRow {
  QString agent_id;
  QString display_name;
  std::array<int, 24> hourly_counts{};
  Provenance provenance = Provenance::Estimated;
};

class DotMatrixHeatmapWidget : public QWidget {
  Q_OBJECT

 public:
  explicit DotMatrixHeatmapWidget(QWidget* parent = nullptr);

  void set_rows(const std::vector<HeatmapRow>& rows);
  void set_window_label(const QString& window);
  void set_selected_agent(const QString& agent_id);
  void set_accent_color(const QColor& color);

  const std::vector<HeatmapRow>& rows() const { return rows_; }
  QString window_label() const { return window_label_; }
  QString selected_agent() const { return selected_agent_; }

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 signals:
  void agent_clicked(const QString& agent_id);
  void agent_filter_requested(const QString& agent_id);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void leaveEvent(QEvent* event) override;

 private:
  struct HitCell {
    int row = -1;
    int hour = -1;
  };
  HitCell hit_test(const QPoint& pos) const;
  QRectF grid_rect() const;

  std::vector<HeatmapRow> rows_;
  QString window_label_ = QStringLiteral("24h");
  QString selected_agent_;
  HitCell hovered_;
  QColor accent_override_;
};

// ---------------------------------------------------------------------------- ActivityScrubberWidget

struct ScrubberEvent {
  QString id;
  QString label;
  QString actor;
  QString status;
  QString timestamp_text;
  double normalized_pos = 0.0;  // clamped to [0.0, 1.0]
  Provenance provenance = Provenance::Measured;
};

class ActivityScrubberWidget : public QWidget {
  Q_OBJECT

 public:
  explicit ActivityScrubberWidget(QWidget* parent = nullptr);

  void set_events(const std::vector<ScrubberEvent>& events);
  void set_window(const QString& window_id);
  void set_cursor(int index);
  void set_playing(bool playing);
  void set_accent_color(const QColor& color);

  void step_forward();
  void step_backward();

  const std::vector<ScrubberEvent>& events() const { return events_; }
  QString current_window() const { return current_window_; }
  int cursor() const { return cursor_; }
  bool is_playing() const { return playing_; }

  QPushButton* window_button(const QString& window_id) const;
  QPushButton* play_button() const { return play_btn_; }
  QPushButton* step_back_button() const { return step_back_btn_; }
  QPushButton* step_forward_button() const { return step_fwd_btn_; }

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 signals:
  void window_changed(const QString& window_id);
  void cursor_changed(int index);

 private:
  class TrackCanvas;

  void update_controls();
  void update_window_buttons();
  void on_playback_tick();

  std::vector<ScrubberEvent> events_;
  QString current_window_ = QStringLiteral("24h");
  int cursor_ = -1;
  bool playing_ = false;
  QColor accent_override_;

  std::map<QString, QPushButton*> window_buttons_;
  QLabel* provenance_badge_ = nullptr;
  TrackCanvas* track_ = nullptr;
  QPushButton* step_back_btn_ = nullptr;
  QPushButton* play_btn_ = nullptr;
  QPushButton* step_fwd_btn_ = nullptr;
  QLabel* readout_label_ = nullptr;
  QTimer* play_timer_ = nullptr;
};

}  // namespace rp::dashboard::ui
