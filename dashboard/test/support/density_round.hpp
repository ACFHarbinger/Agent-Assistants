#pragma once

// Goes round the densities with a page that is open, the way MainWindow does, and says what is
// wrong with the rows the page measured by hand: one that is cut, that its view puts somewhere
// else, that lies over the next, or whose stored size is not what it measures now.

#include <QApplication>
#include <QLayout>
#include <QList>
#include <QRect>
#include <QSize>
#include <QStackedWidget>
#include <QString>
#include <QStringList>
#include <QVBoxLayout>
#include <QWidget>

#include <functional>
#include <string>
#include <utility>

#include "core/theme.hpp"
#include "core/theme_metrics.hpp"
#include "ui/theme/density_style.hpp"
#include "ui/theme/theme_metrics.hpp"

namespace rp::dashboard::test {

struct MeasuredRow {
  const QWidget* widget;
  QRect place;   // where its view has it
  QSize stored;  // the size the page keeps for it
  QSize fresh;   // the same, measured now
};

// Reads the rows of the page as it is now, and adds to `problems` what only that page can tell.
using LookAtRows = std::function<QList<MeasuredRow>(QStringList& problems)>;

// What follows a theme measures again a turn of the event loop later, and views lay out after that.
inline void settle() {
  for (int i = 0; i < 6; ++i) QApplication::processEvents();
}

// What MainWindow does to its window for a density and a text size.
inline void set_density(QWidget& window, UiDensity density, double text = 1.0) {
  ThemeOptions options;
  options.density = density;
  options.font_scale = text;
  window.setProperty(ui::kThemeMetricsProperty, ui::theme_metrics_map(options));
  window.setStyleSheet(QString::fromStdString(stylesheet_for_theme(options)));
  settle();
}

inline QString described(const QRect& r) {
  return QStringLiteral("%1,%2 %3x%4").arg(r.x()).arg(r.y()).arg(r.width()).arg(r.height());
}

// The first rectangle that is not what it was.
inline QString moved(const QList<QRect>& before, const QList<QRect>& after) {
  for (qsizetype i = 0; i < qMin(before.size(), after.size()); ++i)
    if (before[i] != after[i]) return described(before[i]) + " became " + described(after[i]);
  return QStringLiteral("%1 rectangles became %2").arg(before.size()).arg(after.size());
}

// The first child that is outside `box`, smaller than it needs, or over another; empty when all is well.
inline QString cut_child(const QWidget* box) {
  QList<QRect> before;
  for (const QWidget* child : box->findChildren<QWidget*>(Qt::FindDirectChildrenOnly)) {
    if (child->isWindow() || !child->isVisibleTo(box)) continue;
    const QRect at = child->geometry();
    QSize need = child->minimumSizeHint();
    if (child->hasHeightForWidth()) need.setHeight(child->heightForWidth(at.width()));
    need = need.boundedTo(child->maximumSize());
    const QString name = QStringLiteral("%1#%2 (%3)")
                             .arg(QLatin1String(child->metaObject()->className()), child->objectName(), described(at));
    if (!box->rect().contains(at)) return name + " is outside its box, " + described(box->rect());
    if (at.width() < need.width() || at.height() < need.height())
      return name + QStringLiteral(" needs %1x%2").arg(need.width()).arg(need.height());
    for (const QRect& other : before)
      if (other.intersects(at)) return name + " lies over " + described(other);
    before << at;
  }
  return {};
}

// Comfortable, Spacious, Compact and Comfortable again: once with the page shown, and once with
// another page in front of it while the density changes. The window takes `page`, and is made
// `size` at each density, or as small as it goes. `fill` gives the page its content once it is in
// the window, and the same again at each density, which must not move a row.
inline QStringList density_round(QWidget* page, const QSize& size, const LookAtRows& look,
                                 const std::function<void()>& fill = {}) {
  ui::install_density_style();
  QWidget window;
  set_density(window, UiDensity::Comfortable);
  auto* column = new QVBoxLayout(&window);
  auto* pages = new QStackedWidget(&window);
  column->addWidget(pages);
  pages->addWidget(page);
  pages->addWidget(new QWidget);
  // The keyboard stays out of the page: a field that has it is drawn, and measured, with a wider border.
  auto* keyboard = new QWidget(&window);
  keyboard->setFocusPolicy(Qt::StrongFocus);
  keyboard->setFocus();
  window.show();
  if (fill) fill();

  QStringList problems;
  QList<QRect> first;
  QList<QSize> first_sizes;
  for (const bool hidden : {false, true}) {
    for (const UiDensity density :
         {UiDensity::Comfortable, UiDensity::Spacious, UiDensity::Compact, UiDensity::Comfortable}) {
      if (hidden) pages->setCurrentIndex(1);
      settle();
      set_density(window, density);
      pages->setCurrentIndex(0);
      window.resize(size);
      settle();

      const QString when =
          QString::fromStdString(density_id(density)) + (hidden ? ", changed while hidden: " : ": ");
      QStringList found;
      const auto read = [&](QList<QSize>* sizes) {
        QList<QRect> places;
        const QList<MeasuredRow> rows = look(found);
        for (qsizetype i = 0; i < rows.size(); ++i) {
          const MeasuredRow& row = rows[i];
          const QString name = QStringLiteral("row %1 ").arg(i);
          const QRect at = row.widget->geometry();
          if (at != row.place) found << name + "is at " + described(at) + ", its item at " + described(row.place);
          if (row.stored != row.fresh)
            found << name + QStringLiteral("is stored as %1x%2 and measures %3x%4")
                                .arg(row.stored.width()).arg(row.stored.height())
                                .arg(row.fresh.width()).arg(row.fresh.height());
          if (const QString cut = cut_child(row.widget); !cut.isEmpty()) found << name + "is cut: " + cut;
          for (qsizetype j = 0; j < i; ++j)
            if (rows[j].widget->geometry().intersects(at)) found << name + QStringLiteral("lies over row %1").arg(j);
          places << at;
          for (const QWidget* child : row.widget->findChildren<QWidget*>(Qt::FindDirectChildrenOnly))
            places << child->geometry();
          if (sizes) *sizes << row.stored;
        }
        return places;
      };
      QList<QSize> sizes;
      const QList<QRect> places = read(&sizes);
      if (places.isEmpty()) found << QStringLiteral("there are no rows");
      if (first.isEmpty()) {
        first = places;
        first_sizes = sizes;
      }
      if (density == UiDensity::Comfortable && places != first)
        found << "not back where it began: " + moved(first, places);
      if (density != UiDensity::Comfortable && sizes == first_sizes)
        found << QStringLiteral("every row still has its Comfortable size");
      if (fill) {
        fill();
        settle();
        if (const QList<QRect> again = read(nullptr); again != places)
          found << "filling it again moves the rows: " + moved(places, again);
      }
      for (const QString& problem : std::as_const(found)) problems << when + problem;
    }
  }
  return problems;
}

}  // namespace rp::dashboard::test
