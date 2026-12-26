#pragma once

// Theme sizes for widgets that lay out or paint with their own numbers. A name is one from
// resolved_metrics() in core/theme_metrics.hpp ("fs_caption", "space_md", "radius_sm", ...).
//
//   layout     layout->setSpacing(theme_px(this, "space_md"))
//   painting   painter.setFont(theme_font(this, "fs_caption")) in paintEvent
//   a rule     prefer one in the theme stylesheet (core/theme_qss_*.cpp) when a rule can say it
//
// MainWindow puts the resolved sizes on its window, beside the colours (theme_colors.hpp). A
// widget outside one (a test, a screenshot) gets the sizes of the default options. Text sizes
// and control padding change with the theme options, so read them where they are used (a
// paintEvent, a sizeHint, a follow_theme() callback), not once in a constructor.
// Header-only Qt.

#include <QFont>
#include <QSet>
#include <QString>
#include <QVariantMap>
#include <QWidget>
#include <QtGlobal>

#include "core/theme.hpp"
#include "core/theme_metrics.hpp"

namespace rp::dashboard::ui {

inline constexpr const char* kThemeMetricsProperty = "theme_metrics";

inline QVariantMap theme_metrics_map(const ThemeOptions& options) {
  QVariantMap out;
  for (const auto& [name, px] : resolved_metrics(options)) out.insert(QString::fromStdString(name), px);
  return out;
}

// The size in pixels, in the theme of the window `widget` is in. An unknown name is 0, and is
// named once in the log: a zero gap is easier to miss than a missing colour.
inline int theme_px(const QWidget* widget, const QString& name) {
  static const QVariantMap defaults = theme_metrics_map(ThemeOptions{});
  const QVariantMap* sizes = &defaults;
  QVariantMap own;
  for (const QWidget* w = widget; w; w = w->parentWidget()) {
    const QVariant on_window = w->property(kThemeMetricsProperty);
    if (!on_window.isValid()) continue;
    own = on_window.toMap();
    sizes = &own;
    break;
  }
  const auto found = sizes->constFind(name);
  if (found != sizes->constEnd()) return found->toInt();
  static QSet<QString> reported;
  if (!reported.contains(name)) {
    reported.insert(name);
    qWarning("theme_px: no size is named '%s'", qPrintable(name));
  }
  return 0;
}

// The widget's font at one of the text sizes ("fs_micro" ... "fs_display"), for a painter.
inline QFont theme_font(const QWidget* widget, const QString& name) {
  QFont font = widget ? widget->font() : QFont();
  const int px = theme_px(widget, name);
  if (px > 0) font.setPixelSize(px);
  return font;
}

}  // namespace rp::dashboard::ui
