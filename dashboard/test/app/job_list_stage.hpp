// What the job list's tests share: a counted check, a pump for the event loop, and a window's
// worth of room with the job strip along its bottom edge, as in the app.
#pragma once

#include <QApplication>
#include <QElapsedTimer>
#include <QKeyEvent>
#include <QNetworkReply>
#include <QPushButton>
#include <QVBoxLayout>

#include <iostream>
#include <string>

#include "app/job_list_panel.hpp"
#include "app/pipeline_status_strip.hpp"
#include "core/theme.hpp"
#include "net/api_client.hpp"
#include "screens/ca_tasks/fake_control.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::test::job_list {

inline int g_checks = 0;
inline int g_failures = 0;

inline void check(bool cond, const std::string& msg) {
  ++g_checks;
  if (!cond) {
    ++g_failures;
    std::cerr << "FAIL: " << msg << "\n";
  }
}

template <typename Done>
bool pump_until(Done done, int limit_ms = 8000) {
  QElapsedTimer clock;
  clock.start();
  while (!done() && clock.elapsed() < limit_ms) QApplication::processEvents(QEventLoop::AllEvents, 20);
  return done();
}

// Objects given up with deleteLater() go only when asked to here: no event loop is running.
inline void settle() {
  QApplication::processEvents();
  QApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
  QApplication::processEvents();
}

inline void press(QWidget* on, Qt::Key key) {
  QKeyEvent down(QEvent::KeyPress, key, Qt::NoModifier);
  QApplication::sendEvent(on, &down);
}

inline const char kPipeline[] = "/jobs/pipeline?limit=20&summary=1";
inline const char kThree[] = R"({"jobs":[
  {"id":"ex-1","kind":"extract","state":"running","progress":0.42,"status_text":"frame 42/100"},
  {"id":"tr-1","kind":"train","state":"queued"}
]})";
inline const char kRun[] = R"({"runs":[{"id":"wb-1","name":"night sweep","status":"running"}]})";

// The theme as the window applies it: two properties and the stylesheet.
inline void dress(QWidget& host, UiDensity density, double text_scale = 1.0) {
  ThemeOptions options;
  options.density = density;
  options.font_scale = text_scale;
  host.setProperty(ui::kThemeColorsProperty, ui::theme_colors_map(options));
  host.setProperty(ui::kThemeMetricsProperty, ui::theme_metrics_map(options));
  host.setStyleSheet(QString::fromStdString(stylesheet_for_theme(options)));
}

struct Stage {
  explicit Stage(UiDensity density = UiDensity::Comfortable, double text_scale = 1.0) {
    api = control.make_client(&control);
    dress(host, density, text_scale);
    auto* column = new QVBoxLayout(&host);
    column->addStretch(1);
    pill = new QPushButton(QStringLiteral("Jobs"), &host);
    column->addWidget(pill, 0, Qt::AlignRight);
    strip = new PipelineStatusStrip(&host);
    strip->set_api_client(api);
    column->addWidget(strip);
    host.resize(900, 600);
    host.show();
    control.reply("GET /jobs", 200, R"({"jobs":[]})");
    QApplication::processEvents();
  }

  JobListPanel* panel() const { return strip->list_panel(); }
  bool idle() const { return api->findChildren<QNetworkReply*>().isEmpty(); }

  FakeControl control;
  ApiClient* api = nullptr;
  QWidget host;
  QPushButton* pill = nullptr;
  PipelineStatusStrip* strip = nullptr;
};

}  // namespace rp::dashboard::test::job_list
