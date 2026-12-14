// Offscreen Qt 6 GUI test for Phase 4 Hub live data chart widgets:
// RadialGaugeWidget, MirroredThroughputWidget, DotMatrixHeatmapWidget,
// and ActivityScrubberWidget.

#include <QApplication>
#include <QMouseEvent>
#include <QPixmap>
#include <QPushButton>

#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "support/isolated_settings.hpp"
#include "ui/charts/hub_charts.hpp"

namespace {

int g_failures = 0;

void check(bool cond, const std::string& msg) {
  if (!cond) {
    std::cerr << "FAIL: " << msg << "\n";
    ++g_failures;
  }
}

void send_click(QWidget* target, const QPointF& local_pos, Qt::MouseButton button) {
  const QPointF global_pos = target->mapToGlobal(local_pos);
  QMouseEvent press(QEvent::MouseButtonPress, local_pos, global_pos, button, button, Qt::NoModifier);
  QApplication::sendEvent(target, &press);
  QMouseEvent release(QEvent::MouseButtonRelease, local_pos, global_pos, button, Qt::NoButton,
                      Qt::NoModifier);
  QApplication::sendEvent(target, &release);
}

}  // namespace

int main(int argc, char* argv[]) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  using rp::dashboard::ui::ActivityScrubberWidget;
  using rp::dashboard::ui::AgentThroughput;
  using rp::dashboard::ui::DotMatrixHeatmapWidget;
  using rp::dashboard::ui::HeatmapRow;
  using rp::dashboard::ui::MirroredThroughputWidget;
  using rp::dashboard::ui::Provenance;
  using rp::dashboard::ui::RadialGaugeWidget;
  using rp::dashboard::ui::ScrubberEvent;

  // 1. RadialGaugeWidget: unknown state, measured/estimated values, clamping, all themes.
  {
    RadialGaugeWidget gauge;
    gauge.set_label(QStringLiteral("Host CPU"));
    gauge.set_sublabel(QStringLiteral("Unavailable"));
    gauge.resize(160, 172);
    gauge.show();
    app.processEvents();
    check(gauge.is_unknown() && gauge.provenance() == Provenance::Unknown,
          "radial gauge defaults to unknown");
    QPixmap px_unknown = gauge.grab();
    check(!px_unknown.isNull() && px_unknown.width() >= 150, "unknown radial gauge grabs cleanly");

    gauge.set_value(72.5);
    gauge.set_provenance(Provenance::Measured);
    gauge.set_sublabel(QStringLiteral("16 cores"));
    check(!gauge.is_unknown() && std::abs(gauge.value() - 72.5) < 0.01 &&
              gauge.provenance() == Provenance::Measured,
          "radial gauge measured value");

    for (const char* theme : {"obsidian", "velvet", "parchment"}) {
      gauge.setProperty("theme_id", QString::fromLatin1(theme));
      gauge.set_value(95.0);
      app.processEvents();
      QPixmap px = gauge.grab();
      check(!px.isNull(), std::string("radial gauge renders on theme ") + theme);
    }

    gauge.set_value(150.0);
    check(gauge.value() == 100.0, "radial gauge clamps >100 to 100");
    gauge.set_value(-10.0);
    check(gauge.value() == 0.0, "radial gauge clamps <0 to 0");
    gauge.set_value(std::numeric_limits<double>::quiet_NaN());
    check(gauge.value() == 0.0, "radial gauge handles NaN safely");
    gauge.set_provenance(Provenance::Estimated);
    check(gauge.property("provenance").toString() == QStringLiteral("estimated"),
          "provenance dynamic property synced");
  }

  // 2. MirroredThroughputWidget: empty render, populated render, left/right click signals.
  {
    MirroredThroughputWidget chart;
    chart.resize(440, 220);
    chart.show();
    app.processEvents();
    QPixmap px_empty = chart.grab();
    check(!px_empty.isNull(), "empty mirrored throughput chart renders cleanly");

    QString clicked_id;
    QString filtered_id;
    QObject::connect(&chart, &MirroredThroughputWidget::agent_clicked,
                     [&](const QString& id) { clicked_id = id; });
    QObject::connect(&chart, &MirroredThroughputWidget::agent_filter_requested,
                     [&](const QString& id) { filtered_id = id; });

    std::vector<AgentThroughput> rows;
    rows.push_back({QStringLiteral("claude"), QStringLiteral("Claude"), 42, 1280, QColor()});
    rows.push_back({QStringLiteral("gemini"), QStringLiteral("Gemini"), 18, 640, QColor()});
    rows.push_back({QStringLiteral("grok"), QStringLiteral("Grok"), 0, 0, QColor()});
    chart.set_window_label(QStringLiteral("24h"));
    chart.set_data(rows);
    app.processEvents();

    QPixmap px_filled = chart.grab();
    check(!px_filled.isNull(), "populated mirrored throughput chart renders cleanly");

    // Plot rect is adjusted(14, 38, -14, -28) -> width 412, 3 cols -> col 0 center ~82, col 1 center ~220.
    send_click(&chart, QPointF(82.0, 110.0), Qt::LeftButton);
    check(clicked_id == QStringLiteral("claude") && chart.selected_agent() == QStringLiteral("claude"),
          "left-click emits agent_clicked and selects agent");

    send_click(&chart, QPointF(220.0, 110.0), Qt::RightButton);
    check(filtered_id == QStringLiteral("gemini"), "right-click emits agent_filter_requested");
  }

  // 3. DotMatrixHeatmapWidget: empty render, populated render, left/right click signals.
  {
    DotMatrixHeatmapWidget heatmap;
    heatmap.resize(480, 220);
    heatmap.show();
    app.processEvents();
    QPixmap px_empty = heatmap.grab();
    check(!px_empty.isNull(), "empty heatmap renders cleanly");

    QString clicked_id;
    QString filtered_id;
    QObject::connect(&heatmap, &DotMatrixHeatmapWidget::agent_clicked,
                     [&](const QString& id) { clicked_id = id; });
    QObject::connect(&heatmap, &DotMatrixHeatmapWidget::agent_filter_requested,
                     [&](const QString& id) { filtered_id = id; });

    HeatmapRow r1;
    r1.agent_id = QStringLiteral("claude");
    r1.display_name = QStringLiteral("Claude");
    r1.provenance = Provenance::Measured;
    r1.hourly_counts[9] = 4;
    r1.hourly_counts[14] = 12;

    HeatmapRow r2;
    r2.agent_id = QStringLiteral("gemini");
    r2.display_name = QStringLiteral("Gemini");
    r2.provenance = Provenance::Estimated;
    r2.hourly_counts[10] = 3;

    heatmap.set_rows({r1, r2});
    app.processEvents();
    QPixmap px_filled = heatmap.grab();
    check(!px_filled.isNull(), "populated heatmap renders cleanly");

    // Grid rect is adjusted(96, 50, -14, -14) -> y in [50, 206], 2 rows -> row 0 y~89, row 1 y~167.
    send_click(&heatmap, QPointF(200.0, 89.0), Qt::LeftButton);
    check(clicked_id == QStringLiteral("claude"), "heatmap left-click emits agent_clicked");

    send_click(&heatmap, QPointF(200.0, 167.0), Qt::RightButton);
    check(filtered_id == QStringLiteral("gemini"), "heatmap right-click emits agent_filter_requested");
  }

  // 4. ActivityScrubberWidget: empty render, window buttons, stepping, replay toggle.
  {
    ActivityScrubberWidget scrubber;
    scrubber.resize(560, 132);
    scrubber.show();
    app.processEvents();
    check(scrubber.current_window() == QStringLiteral("24h"), "scrubber defaults to 24h window");
    check(!scrubber.play_button()->isEnabled() && !scrubber.step_forward_button()->isEnabled(),
          "empty scrubber disables transport buttons");
    QPixmap px_empty = scrubber.grab();
    check(!px_empty.isNull(), "empty scrubber renders cleanly");

    QString last_window;
    int last_cursor = -99;
    QObject::connect(&scrubber, &ActivityScrubberWidget::window_changed,
                     [&](const QString& w) { last_window = w; });
    QObject::connect(&scrubber, &ActivityScrubberWidget::cursor_changed,
                     [&](int idx) { last_cursor = idx; });

    QPushButton* btn_7d = scrubber.window_button(QStringLiteral("7d"));
    check(btn_7d != nullptr, "7d window button exists");
    if (btn_7d) btn_7d->click();
    check(last_window == QStringLiteral("7d") && scrubber.current_window() == QStringLiteral("7d"),
          "clicking 7d button emits window_changed");

    QPushButton* btn_all = scrubber.window_button(QStringLiteral("all"));
    check(btn_all != nullptr, "all window button exists");
    if (btn_all) btn_all->click();
    check(last_window == QStringLiteral("all"), "clicking all button emits window_changed");

    std::vector<ScrubberEvent> events;
    events.push_back({QStringLiteral("e1"), QStringLiteral("Task created"), QStringLiteral("claude"),
                      QStringLiteral("completed"), QStringLiteral("10:00:00Z"), 0.0,
                      Provenance::Measured});
    events.push_back({QStringLiteral("e2"), QStringLiteral("Wake sent"), QStringLiteral("hub"),
                      QStringLiteral("paused"), QStringLiteral("10:05:00Z"), 0.5,
                      Provenance::Measured});
    events.push_back({QStringLiteral("e3"), QStringLiteral("Build failed"), QStringLiteral("gemini"),
                      QStringLiteral("failed"), QStringLiteral("10:12:00Z"), 1.0,
                      Provenance::Measured});
    scrubber.set_events(events);
    app.processEvents();
    check(scrubber.cursor() == 2, "populated scrubber starts at latest event");
    check(scrubber.play_button()->isEnabled() && scrubber.step_back_button()->isEnabled(),
          "populated scrubber enables play and step back");

    scrubber.step_backward();
    check(scrubber.cursor() == 1 && last_cursor == 1, "step_backward emits cursor_changed");
    scrubber.step_forward();
    check(scrubber.cursor() == 2 && last_cursor == 2, "step_forward emits cursor_changed");

    scrubber.set_playing(true);
    check(scrubber.is_playing(), "set_playing(true) activates replay");
    scrubber.set_playing(false);
    check(!scrubber.is_playing(), "set_playing(false) stops replay");

    QPixmap px_filled = scrubber.grab();
    check(!px_filled.isNull(), "populated scrubber renders cleanly");
  }

  if (g_failures == 0) {
    std::cout << "hub_charts_test: all tests passed\n";
    return 0;
  }
  std::cerr << "hub_charts_test: " << g_failures << " failure(s)\n";
  return 1;
}
