#pragma once

// Pure Qt 6 QPainter live data views for Agent-Assistants Hub (Phase 4 & R3):
//   - RadialGaugeWidget: 270-degree arc ring meter with provenance pill.
//   - MirroredThroughputWidget: 24h mirrored agent throughput bar chart.
//   - DotMatrixHeatmapWidget: 24h x Agents dot-matrix activity heatmap.
//   - ActivityScrubberWidget: interactive timeline replay scrubber with window selector.
//   - OrionConstellationWidget: Orion constellation of agent nodes + collaboration/stuck edges.
//   - HandoffRibbonWidget: AA #383 weighted bezier ribbon flow for agent handoffs.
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
  void set_reduced_motion(bool reduced);

  void step_forward();
  void step_backward();

  const std::vector<ScrubberEvent>& events() const { return events_; }
  QString current_window() const { return current_window_; }
  int cursor() const { return cursor_; }
  bool is_playing() const { return playing_; }
  bool reduced_motion() const { return reduced_motion_; }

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
  bool reduced_motion_ = false;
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

// ---------------------------------------------------------------------------- OrionConstellationWidget

struct OrionNode {
  QString agent_id;
  QString display_name;
  QString role;
  int64_t activity_weight = 0;
  bool team_member = false;
  bool stuck = false;
  QString stuck_reason;
  Provenance provenance = Provenance::Unknown;
  QColor accent;
};

struct OrionEdge {
  QString from_agent;
  QString to_agent;
  int64_t count = 1;
  QString kind = QStringLiteral("handoff");  // handoff, wake, collab, blocked
  bool stuck = false;
  QString detail;
  Provenance provenance = Provenance::Estimated;
};

class OrionConstellationWidget : public QWidget {
  Q_OBJECT

 public:
  explicit OrionConstellationWidget(QWidget* parent = nullptr);

  void set_graph(const std::vector<OrionNode>& nodes, const std::vector<OrionEdge>& edges);
  void set_window_label(const QString& window);
  void set_selected_agent(const QString& agent_id);
  void set_accent_color(const QColor& color);
  void set_reduced_motion(bool reduced);

  const std::vector<OrionNode>& nodes() const { return nodes_; }
  const std::vector<OrionEdge>& edges() const { return edges_; }
  QString window_label() const { return window_label_; }
  QString selected_agent() const { return selected_agent_; }
  bool reduced_motion() const { return reduced_motion_; }
  int stuck_count() const;

  // Exposed for deterministic hit-test verification in GUI tests.
  QPointF node_center_for_test(const QString& agent_id) const;

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 signals:
  void agent_clicked(const QString& agent_id);
  void agent_filter_requested(const QString& agent_id);
  void edge_clicked(const QString& from_agent, const QString& to_agent);
  void timeline_drawer_requested(const QString& focus_id, const QString& title,
                                 const QString& summary, Provenance provenance);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void leaveEvent(QEvent* event) override;
  void showEvent(QShowEvent* event) override;
  void hideEvent(QHideEvent* event) override;

 private:
  struct NodeLayout {
    QPointF center;
    qreal radius = 18.0;
  };

  QRectF canvas_rect() const;
  std::vector<NodeLayout> compute_layout() const;
  int hit_test_node(const QPointF& pos) const;
  int hit_test_edge(const QPointF& pos) const;
  Provenance aggregate_provenance() const;
  void sync_pulse_timer();

  std::vector<OrionNode> nodes_;
  std::vector<OrionEdge> edges_;
  QString window_label_ = QStringLiteral("24h");
  QString selected_agent_;
  int hovered_node_ = -1;
  int hovered_edge_ = -1;
  bool reduced_motion_ = false;
  qreal pulse_phase_ = 0.0;
  QTimer* pulse_timer_ = nullptr;
  QColor accent_override_;
};

// ---------------------------------------------------------------------------- HandoffRibbonWidget

struct HandoffFlow {
  QString from_agent;
  QString from_label;
  QString to_agent;
  QString to_label;
  int64_t count = 1;
  QString kind = QStringLiteral("handoff");  // handoff, wake, review, blocked
  bool stuck = false;
  QString detail;
  Provenance provenance = Provenance::Estimated;
};

class HandoffRibbonWidget : public QWidget {
  Q_OBJECT

 public:
  explicit HandoffRibbonWidget(QWidget* parent = nullptr);

  void set_flows(const std::vector<HandoffFlow>& flows);
  void set_window_label(const QString& window);
  void set_selected_agent(const QString& agent_id);
  void set_accent_color(const QColor& color);
  void set_reduced_motion(bool reduced);

  const std::vector<HandoffFlow>& flows() const { return flows_; }
  QString window_label() const { return window_label_; }
  QString selected_agent() const { return selected_agent_; }
  bool reduced_motion() const { return reduced_motion_; }

  QSize sizeHint() const override;
  QSize minimumSizeHint() const override;

 signals:
  void agent_clicked(const QString& agent_id);
  void agent_filter_requested(const QString& agent_id);
  void flow_clicked(const QString& from_agent, const QString& to_agent);
  void timeline_drawer_requested(const QString& focus_id, const QString& title,
                                 const QString& summary, Provenance provenance);

 protected:
  void paintEvent(QPaintEvent* event) override;
  void mousePressEvent(QMouseEvent* event) override;
  void mouseMoveEvent(QMouseEvent* event) override;
  void leaveEvent(QEvent* event) override;

 private:
  struct RailSlot {
    QString agent_id;
    QString label;
    int64_t total = 0;
    QRectF rect;
    bool stuck = false;
    Provenance provenance = Provenance::Unknown;
  };
  struct RibbonGeom {
    int flow_index = -1;
    qreal y0_top = 0.0;
    qreal y0_bot = 0.0;
    qreal y1_top = 0.0;
    qreal y1_bot = 0.0;
    qreal x0 = 0.0;
    qreal x1 = 0.0;
  };
  struct LayoutCache {
    std::vector<RailSlot> left_rails;
    std::vector<RailSlot> right_rails;
    std::vector<RibbonGeom> ribbons;
  };

  QRectF plot_rect() const;
  LayoutCache compute_layout() const;
  int hit_test_ribbon(const QPointF& pos, const LayoutCache& layout) const;
  QString hit_test_rail(const QPointF& pos, const LayoutCache& layout, QString* label_out = nullptr,
                        Provenance* prov_out = nullptr) const;
  Provenance aggregate_provenance() const;

  std::vector<HandoffFlow> flows_;
  QString window_label_ = QStringLiteral("24h");
  QString selected_agent_;
  int hovered_flow_ = -1;
  QString hovered_agent_;
  bool reduced_motion_ = false;
  QColor accent_override_;
};

}  // namespace rp::dashboard::ui
