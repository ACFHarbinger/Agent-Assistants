#pragma once

// Theme sizes for widgets that lay out or paint with their own numbers. A name is one from
// resolved_metrics() in core/theme_metrics.hpp ("fs_caption", "space_md", "radius_sm", ...).
//
//   layout     theme_gaps(this, layout, "space_md", {"space_xxl", "space_xl"})
//   a grid     theme_grid_gaps(this, grid, "space_xl", "space_sm")
//   painting   painter.setFont(theme_font(this, "fs_caption")) in paintEvent
//   a dialog   resize(theme_scaled_size(this, {650, 440}))
//   a rule     prefer one in the theme stylesheet (core/theme_qss_*.cpp) when a rule can say it
//
// MainWindow puts the resolved sizes on its window, beside the colours (theme_colors.hpp). A
// widget outside one (a test, a screenshot) gets the sizes of the default options. Every size
// but the focus ring changes with the theme options, so read them where they are used (a
// paintEvent, a sizeHint, a follow_theme() callback), not once in a constructor: theme_gaps()
// does that for a layout. Header-only Qt.

#include <QFont>
#include <QLayout>
#include <QPointer>
#include <QSet>
#include <QSize>
#include <QString>
#include <QStringList>
#include <QVariantMap>
#include <QWidget>
#include <QtGlobal>

#include <functional>
#include <initializer_list>
#include <utility>

#include "core/theme.hpp"
#include "core/theme_metrics.hpp"
#include "ui/theme/theme_colors.hpp"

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

namespace detail_theme_gaps {

// "0" is no gap; any other word is a size name.
inline int size(const QWidget* owner, const QString& name) {
  return name == QLatin1String("0") ? 0 : theme_px(owner, name);
}

// Runs `apply` now and after every theme change, while `layout` and `owner` both live. Setting
// the same layout again replaces what it follows.
inline void follow(QWidget* owner, QLayout* layout, const char* what, std::function<void()> apply) {
  apply();
  const QString purpose =
      QStringLiteral("%1:%2").arg(QLatin1String(what)).arg(reinterpret_cast<quintptr>(layout), 0, 16);
  delete owner->findChild<QObject*>(purpose, Qt::FindDirectChildrenOnly);
  auto* follower = new ThemeFollower(owner, std::move(apply));
  follower->setObjectName(purpose);
  QObject::connect(layout, &QObject::destroyed, follower, &QObject::deleteLater);
}

}  // namespace detail_theme_gaps

// Sets a layout's spacing and margins from the theme's sizes, and again whenever the theme
// changes, so a screen that is open when the density changes moves with it.
//   spacing   a size name; nullptr leaves the spacing as it is
//   margins   none leaves them as they are; one name is all four sides; two are (left and
//             right, top and bottom); four are (left, top, right, bottom). "0" is no margin.
// `owner` is the widget the layout is on, or one above it that lives as long.
inline void theme_gaps(QWidget* owner, QLayout* layout, const char* spacing,
                       std::initializer_list<const char*> margins = {}) {
  QStringList sides;
  for (const char* name : margins) sides << QString::fromLatin1(name);
  if (sides.size() == 1) sides = QStringList{sides[0], sides[0], sides[0], sides[0]};
  if (sides.size() == 2) sides = QStringList{sides[0], sides[1], sides[0], sides[1]};
  if (!sides.isEmpty() && sides.size() != 4) {
    qWarning("theme_gaps: margins are one, two or four names, not %d", static_cast<int>(sides.size()));
    sides.clear();
  }
  const QString gap = QString::fromLatin1(spacing ? spacing : "");
  const QPointer<QLayout> at(layout);
  detail_theme_gaps::follow(owner, layout, "themeGaps", [owner, at, gap, sides] {
    if (!at) return;
    using detail_theme_gaps::size;
    if (!gap.isEmpty()) at->setSpacing(size(owner, gap));
    if (sides.size() == 4) {
      at->setContentsMargins(size(owner, sides[0]), size(owner, sides[1]), size(owner, sides[2]),
                             size(owner, sides[3]));
    }
  });
}

// The same for a QGridLayout or QFormLayout whose columns and rows are not equally far apart.
template <typename Grid>
inline void theme_grid_gaps(QWidget* owner, Grid* grid, const char* horizontal, const char* vertical) {
  const QString h = QString::fromLatin1(horizontal);
  const QString v = QString::fromLatin1(vertical);
  const QPointer<Grid> at(grid);
  detail_theme_gaps::follow(owner, grid, "themeGridGaps", [owner, at, h, v] {
    if (!at) return;
    at->setHorizontalSpacing(detail_theme_gaps::size(owner, h));
    at->setVerticalSpacing(detail_theme_gaps::size(owner, v));
  });
}

// A dialog's first size: the one designed for 100% text, grown with the text scale so the same
// words fit, and kept inside the window it opens over.
inline QSize theme_scaled_size(const QWidget* dialog, const QSize& at_100) {
  const int body = theme_px(dialog, QStringLiteral("fs_body"));
  const int plain = theme_px(nullptr, QStringLiteral("fs_body"));
  QSize size = at_100 * (plain > 0 ? static_cast<double>(body) / plain : 1.0);
  if (const QWidget* over = dialog ? dialog->parentWidget() : nullptr) size = size.boundedTo(over->size() * 0.9);
  return size;
}

}  // namespace rp::dashboard::ui
