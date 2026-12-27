#pragma once

// The gaps of a layout nobody gave any: the style's own, stretched by the density.
//
// Three layouts in four set no spacing, and leave it to the application's style (Breeze on a
// KDE desktop, Fusion in the tests). This stands in front of that style and changes the six
// answers a layout asks for, so those gaps follow the density as theme_gaps() does, with no
// line in the screen that has them. At Comfortable every answer is the style's.
//
// A layout asks again after a change of theme: the new stylesheet sends StyleChange, on which a
// widget drops what its layout had measured. Header-only Qt.

#include <QApplication>
#include <QProxyStyle>
#include <QStyleOption>
#include <QVariant>
#include <QWidget>

#include "core/theme_metrics.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::ui {

class DensityStyle final : public QProxyStyle {
 public:
  explicit DensityStyle(const QString& base) : QProxyStyle(base) {}

  int pixelMetric(PixelMetric metric, const QStyleOption* option, const QWidget* widget) const override {
    const int px = QProxyStyle::pixelMetric(metric, option, widget);
    switch (metric) {
      case PM_LayoutLeftMargin:
      case PM_LayoutTopMargin:
      case PM_LayoutRightMargin:
      case PM_LayoutBottomMargin:
      case PM_LayoutHorizontalSpacing:
      case PM_LayoutVerticalSpacing:
        return density_gap(px, percent(widget));
      default:
        return px;
    }
  }

 private:
  // A layout asks for each gap by itself, so this looks at windows only and not at every widget
  // on the way up. A dialog has the density of the window it opened over.
  static int percent(const QWidget* widget) {
    for (const QWidget* w = widget ? widget->window() : nullptr; w;
         w = w->parentWidget() ? w->parentWidget()->window() : nullptr) {
      const QVariant sizes = w->property(kThemeMetricsProperty);
      if (sizes.isValid()) return sizes.toMap().value(QStringLiteral("gap_percent"), 100).toInt();
    }
    return 100;
  }
};

inline bool has_density_style() { return dynamic_cast<DensityStyle*>(QApplication::style()) != nullptr; }

// Puts it in front of the style the application has. Best before the first window is built (a new
// style is applied to every widget there is), and again if the desktop replaces the style.
inline void install_density_style() {
  if (has_density_style()) return;
  QApplication::setStyle(new DensityStyle(QApplication::style()->name()));
}

}  // namespace rp::dashboard::ui
