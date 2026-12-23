#pragma once

// Changes the theme of a screen that is already open, the way MainWindow does, and says what
// colour a token has in a theme.

#include <QApplication>
#include <QColor>
#include <QWidget>

#include <string>

#include "core/theme.hpp"

namespace rp::dashboard::test {

inline void switch_theme(QWidget* window, const std::string& theme_id) {
  ThemeOptions options;
  options.theme_id = theme_id;
  window->setProperty("theme_id", QString::fromStdString(theme_id));
  window->setStyleSheet(QString::fromStdString(stylesheet_for_theme(options)));
  QApplication::processEvents();
}

inline QColor token_colour(const std::string& theme_id, const std::string& token) {
  ThemeOptions options;
  options.theme_id = theme_id;
  return QColor(QString::fromStdString(resolved_palette(options).at(token)));
}

}  // namespace rp::dashboard::test
