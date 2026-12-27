#pragma once

#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::atlas {

// Local Atlas rules need the same palette and sizes as the surrounding window.
// Resolve only @tokens. Data colours and artwork are independent of the UI theme.
inline QString resolved_style(const QWidget* widget, const QString& pattern) {
  static const QRegularExpression token(QStringLiteral("@([a-z][a-z0-9_]*)"));
  auto matches = token.globalMatch(pattern);
  QString out;
  qsizetype start = 0;
  while (matches.hasNext()) {
    const auto match = matches.next();
    const QString key = match.captured(1);
    out += QStringView(pattern).mid(start, match.capturedStart() - start);
    if (key.startsWith("fs_") || key.startsWith("space_") || key.startsWith("radius_") ||
        key == "row_height" || key == "card_pad") {
      out += QString::number(ui::theme_px(widget, key)) + "px";
    } else {
      const auto color = ui::theme_color(widget, key);
      if (!color.isValid()) qWarning("Unknown Atlas colour token %s", qPrintable(key));
      out += color.isValid() ? color.name() : match.captured();
    }
    start = match.capturedEnd();
  }
  out += QStringView(pattern).mid(start);
  return out;
}

inline void set_style(QWidget* widget, const QString& pattern) {
  widget->setProperty("atlasStylePattern", pattern);
  const auto apply = [widget] {
    const auto sheet = resolved_style(widget, widget->property("atlasStylePattern").toString());
    if (widget->styleSheet() != sheet) widget->setStyleSheet(sheet);
  };
  ui::follow_theme(widget, QStringLiteral("atlasStyleFollower"), apply);
  apply();
}

}  // namespace rp::dashboard::atlas
