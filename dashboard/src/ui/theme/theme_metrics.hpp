#pragma once

// Theme sizes for widgets that lay out or paint with their own numbers. A name is one from
// resolved_metrics() in core/theme_metrics.hpp ("fs_caption", "space_md", "radius_sm", ...).
//
//   layout     theme_gaps(this, layout, "space_md", {"space_xxl", "space_xl"})
//   a grid     theme_grid_gaps(this, grid, "space_xl", "space_sm")
//   one space  theme_add_space(this, row, "space_md") for addSpacing(8)
//   a list     theme_list_gap(list, "space_xs") for QListView::setSpacing(4)
//   a label    theme_label_margin(label, "space_md") for QLabel::setMargin(8)
//   wrapping   theme_flow_gaps(this, flow, "space_sm", "space_xs") for a FlowLayout(6, 4)
//   nothing    a layout given no gaps has the style's own, which follow the density too
//              (density_style.hpp)
//   painting   painter.setFont(theme_font(this, "fs_caption")) in paintEvent
//   a dialog   resize(theme_scaled_size(this, {650, 440}))
//   a rule     prefer one in the theme stylesheet (core/theme_qss_*.cpp) when a rule can say it
//
// MainWindow puts the resolved sizes on its window, beside the colours (theme_colors.hpp). A
// widget outside one (a test, a screenshot) gets the sizes of the default options. Every size
// but the focus ring changes with the theme options, so read them where they are used (a
// paintEvent, a sizeHint, a follow_theme() callback), not once in a constructor: theme_gaps()
// does that for a layout. Header-only Qt.

#include <QBoxLayout>
#include <QFont>
#include <QLabel>
#include <QLayout>
#include <QList>
#include <QListView>
#include <QPointer>
#include <QSet>
#include <QSize>
#include <QSpacerItem>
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

// A gap in the theme of the window `owner` is in: a size name ("space_md"), or a number, which
// is that many pixels at Comfortable and follows the density as the names do. "0" is no gap.
// Prefer a name; a number is for a gap that is none of them.
inline int theme_gap(const QWidget* owner, const QString& name) {
  bool number = false;
  const int px = name.toInt(&number);
  return number ? density_gap(px, theme_px(owner, QStringLiteral("gap_percent"))) : theme_px(owner, name);
}

namespace detail_theme_gaps {

// Gives `set` the sizes of `gaps` in pixels now, and again after a theme change that made any of
// them another number, while `layout` and `owner` both live. A change that leaves them alone
// leaves the layout alone: setting a gap to what it was makes Qt measure the layout again, which
// moves what is around a page that is not even shown. Setting the same `what` again replaces what
// it follows.
inline void follow(QWidget* owner, QLayout* layout, const char* purpose_name, const void* what,
                   const QStringList& gaps, std::function<void(const QList<int>&)> set) {
  std::function<void()> apply = [owner, gaps, set = std::move(set), last = QList<int>()]() mutable {
    QList<int> now;
    for (const QString& gap : gaps) now << theme_gap(owner, gap);
    if (now == last) return;
    last = now;
    set(now);
  };
  apply();
  const QString purpose =
      QStringLiteral("%1:%2").arg(QLatin1String(purpose_name)).arg(reinterpret_cast<quintptr>(what), 0, 16);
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
// Each is what theme_gap() takes.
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
  const bool spaced = !gap.isEmpty();
  const QStringList gaps = (spaced ? QStringList{gap} : QStringList()) + sides;
  detail_theme_gaps::follow(owner, layout, "themeGaps", layout, gaps, [at, spaced](const QList<int>& px) {
    if (!at) return;
    if (spaced) at->setSpacing(px[0]);
    if (px.size() >= 4) at->setContentsMargins(px[px.size() - 4], px[px.size() - 3], px[px.size() - 2], px.last());
  });
}

// The same for a QGridLayout or QFormLayout whose columns and rows are not equally far apart.
template <typename Grid>
inline void theme_grid_gaps(QWidget* owner, Grid* grid, const char* horizontal, const char* vertical) {
  const QString h = QString::fromLatin1(horizontal);
  const QString v = QString::fromLatin1(vertical);
  const QPointer<Grid> at(grid);
  detail_theme_gaps::follow(owner, grid, "themeGridGaps", grid, {h, v}, [at](const QList<int>& px) {
    if (!at) return;
    at->setHorizontalSpacing(px[0]);
    at->setVerticalSpacing(px[1]);
  });
}

// One space between two items of a row or a column, for QBoxLayout::addSpacing().
inline void theme_add_space(QWidget* owner, QBoxLayout* layout, const char* name) {
  const bool across = layout->direction() == QBoxLayout::LeftToRight || layout->direction() == QBoxLayout::RightToLeft;
  auto* space = new QSpacerItem(0, 0, QSizePolicy::Minimum, QSizePolicy::Minimum);
  layout->addSpacerItem(space);
  const QString gap = QString::fromLatin1(name);
  const QPointer<QBoxLayout> at(layout);
  detail_theme_gaps::follow(owner, layout, "themeSpace", space, {gap}, [at, space, across](const QList<int>& px) {
    if (!at || at->indexOf(space) < 0) return;  // the layout, or the space in it, is gone
    space->changeSize(across ? px[0] : 0, across ? 0 : px[0], across ? QSizePolicy::Fixed : QSizePolicy::Minimum,
                      across ? QSizePolicy::Minimum : QSizePolicy::Fixed);
    at->invalidate();
  });
}

// The gaps of a layout that wraps (FlowLayout): between its items, and between its lines.
template <class Flow>
void theme_flow_gaps(QWidget* owner, Flow* flow, const char* across, const char* down) {
  const QPointer<Flow> at(flow);
  const QString a = QString::fromLatin1(across);
  const QString d = QString::fromLatin1(down);
  detail_theme_gaps::follow(owner, flow, "themeFlowGaps", flow, {a, d}, [at](const QList<int>& px) {
    if (at) at->set_gaps(px[0], px[1]);
  });
}

// The space around a label's text.
inline void theme_label_margin(QLabel* label, const char* name) {
  const QString gap = QString::fromLatin1(name);
  const auto apply = [label, gap] {
    const int px = theme_gap(label, gap);
    if (label->margin() != px) label->setMargin(px);
  };
  apply();
  follow_theme(label, QStringLiteral("themeLabelMargin"), apply);
}

// The space around each item of a list view.
inline void theme_list_gap(QListView* list, const char* name) {
  const QString gap = QString::fromLatin1(name);
  const auto apply = [list, gap] {
    const int px = theme_gap(list, gap);
    if (list->spacing() != px) list->setSpacing(px);
  };
  apply();
  follow_theme(list, QStringLiteral("themeListGap"), apply);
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
