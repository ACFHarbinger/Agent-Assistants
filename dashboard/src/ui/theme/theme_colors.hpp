#pragma once

// Theme tokens for widgets that set their own colours. A token is a name from
// resolved_palette() in core/theme.hpp ("ok", "warn", "muted", "surface_alt", ...).
//
//   label      set_label_tone(label, "warn")            a rule in the theme stylesheet
//   heading    set_text_role(label, "title")            likewise, as are set_keycap and
//                                                       set_on_surface
//   rich text  set_themed_html(label, "<b style='color:@ok'>…")
//   table row  set_item_tone / set_item_tint            repainted when the theme changes
//   painting   theme_color(this, "muted") in paintEvent
//
// MainWindow puts the resolved palette on its window. A widget outside one (a test, a
// screenshot) can set "theme_id" on its own window; without either the default theme applies.
// Header-only Qt.

#include <QAbstractItemModel>
#include <QAbstractItemView>
#include <QColor>
#include <QEvent>
#include <QLabel>
#include <QListWidgetItem>
#include <QRegularExpression>
#include <QSignalBlocker>
#include <QStyle>
#include <QTableWidgetItem>
#include <QTreeWidgetItem>
#include <QVariantMap>
#include <QWidget>

#include <functional>
#include <map>
#include <string>
#include <utility>

#include "core/agent_colors.hpp"
#include "core/theme.hpp"

namespace rp::dashboard::ui {

inline constexpr const char* kThemeColorsProperty = "theme_colors";

inline QVariantMap theme_colors_map(const ThemeOptions& options) {
  QVariantMap out;
  for (const auto& [token, hex] : resolved_palette(options)) {
    out.insert(QString::fromStdString(token), QString::fromStdString(hex));
  }
  return out;
}

// The token's colour in the theme of the window `widget` is in; invalid for an unknown token.
inline QColor theme_color(const QWidget* widget, const QString& token) {
  QString id;
  for (const QWidget* w = widget; w; w = w->parentWidget()) {
    const QVariant colors = w->property(kThemeColorsProperty);
    if (colors.isValid()) return QColor(colors.toMap().value(token).toString());
    id = w->property("theme_id").toString();
    if (!id.isEmpty()) break;
  }
  static std::map<std::string, QVariantMap> stock;
  const std::string theme = normalize_theme_id(id.toStdString());
  auto it = stock.find(theme);
  if (it == stock.end()) {
    ThemeOptions options;
    options.theme_id = theme;
    it = stock.emplace(theme, theme_colors_map(options)).first;
  }
  return QColor(it->second.value(token).toString());
}

// `color` moved towards the theme's text colour until it reads as text on `background`.
// For colours that carry data (a node category) and are also written with.
inline QColor readable_on(const QWidget* widget, const QColor& color, const QColor& background) {
  const QColor text = theme_color(widget, QStringLiteral("text"));
  QColor out = color;
  for (int step = 1; step <= 10; ++step) {
    if (contrast_ratio(out.name().toStdString(), background.name().toStdString()) >= kContrastWarn) break;
    const auto mix = [step](int from, int to) { return from + (to - from) * step / 10; };
    out = QColor(mix(color.red(), text.red()), mix(color.green(), text.green()),
                 mix(color.blue(), text.blue()));
  }
  return out;
}

// Calls `apply` when the widget's style changes, which is what a theme change is to a widget.
class ThemeFollower : public QObject {
 public:
  ThemeFollower(QWidget* widget, std::function<void()> apply)
      : QObject(widget), apply_(std::move(apply)) {
    widget->installEventFilter(this);
  }

  bool eventFilter(QObject*, QEvent* event) override {
    if (event->type() == QEvent::StyleChange && !applying_) {
      applying_ = true;
      apply_();
      applying_ = false;
    }
    return false;
  }

 private:
  std::function<void()> apply_;
  bool applying_ = false;
};

// One follower per widget and purpose, however often the caller sets a colour.
inline void follow_theme(QWidget* widget, const QString& purpose, std::function<void()> apply) {
  if (widget->findChild<QObject*>(purpose, Qt::FindDirectChildrenOnly)) return;
  auto* follower = new ThemeFollower(widget, std::move(apply));
  follower->setObjectName(purpose);
}

// Sets a property the theme stylesheet selects on, and restyles the widget if it changed.
inline void set_style_property(QWidget* widget, const char* name, const QVariant& value) {
  if (widget->property(name) == value) return;
  widget->setProperty(name, value);
  widget->style()->unpolish(widget);
  widget->style()->polish(widget);
}

// "muted", "secondary", "ok", "warn", "error" or "info"; "" is the default text colour.
inline void set_label_tone(QLabel* label, const char* tone) {
  set_style_property(label, "tone", QString::fromLatin1(tone));
}

// Small print, in the theme's caption size.
inline void set_caption(QLabel* label, const char* tone = "muted") {
  label->setProperty("caption", true);
  set_label_tone(label, tone);
}

// A framed notice in the tone's colour.
inline void set_boxed_tone(QLabel* label, const char* tone) {
  label->setProperty("boxed", true);
  set_label_tone(label, tone);
}

// "title" for the heading of a dialog or page, "section" for a heading inside it.
inline void set_text_role(QLabel* label, const char* role) {
  set_style_property(label, "textRole", QString::fromLatin1(role));
}

// A label on a card or another filled surface: it shows that surface, not the window's colour.
inline void set_on_surface(QLabel* label) { set_style_property(label, "onSurface", true); }

// The name of a key, drawn as a key cap.
inline void set_keycap(QLabel* label) { set_style_property(label, "keycap", true); }

// A rounded status chip: "ok", "warn", "error", "info" or "muted".
inline void set_chip_tone(QLabel* label, const char* tone) {
  set_style_property(label, "pillTone", QString::fromLatin1(tone));
}

// Rich text whose colours are written as tokens: "<span style='color:@warn'>".
inline void set_themed_html(QLabel* label, const QString& html) {
  label->setProperty("themed_html", html);
  const auto apply = [label] {
    static const QRegularExpression token(QStringLiteral("color:@([a-z_]+)"));
    const QString source = label->property("themed_html").toString();
    QString out;
    qsizetype done = 0;
    for (auto it = token.globalMatch(source); it.hasNext();) {
      const auto match = it.next();
      out += source.mid(done, match.capturedStart() - done);
      out += QStringLiteral("color:") + theme_color(label, match.captured(1)).name();
      done = match.capturedEnd();
    }
    label->setText(out + source.mid(done));
  };
  apply();
  follow_theme(label, QStringLiteral("themedHtml"), apply);
}

// ---------------------------------------------------------------------------
// Rows of a table, tree or list. The token is kept on the item, so the view can colour it
// again after a theme change without the panel rebuilding its rows.
// ---------------------------------------------------------------------------

inline constexpr int kItemToneRole = Qt::UserRole + 4101;
inline constexpr int kItemTintRole = Qt::UserRole + 4102;

inline QColor row_tint(const QWidget* widget, const QString& token) {
  QColor tint = theme_color(widget, token);
  if (tint.isValid()) tint.setAlpha(kRowTintAlpha);
  return tint;
}

inline void recolor_items(QAbstractItemView* view) {
  QAbstractItemModel* model = view->model();
  if (!model) return;
  {
    // A new colour is not an edit: no itemChanged, and no re-sort halfway through.
    const QSignalBlocker quiet(model);
    const std::function<void(const QModelIndex&)> walk = [&](const QModelIndex& parent) {
      for (int row = 0; row < model->rowCount(parent); ++row) {
        for (int column = 0; column < model->columnCount(parent); ++column) {
          const QModelIndex index = model->index(row, column, parent);
          const QString tone = index.data(kItemToneRole).toString();
          if (!tone.isEmpty()) model->setData(index, theme_color(view, tone), Qt::ForegroundRole);
          const QString tint = index.data(kItemTintRole).toString();
          if (!tint.isEmpty()) model->setData(index, row_tint(view, tint), Qt::BackgroundRole);
        }
        const QModelIndex first = model->index(row, 0, parent);
        if (model->hasChildren(first)) walk(first);
      }
    };
    walk({});
  }
  view->viewport()->update();
}

inline void follow_items(QAbstractItemView* view) {
  follow_theme(view, QStringLiteral("themedItems"), [view] { recolor_items(view); });
}

// `tone` "" leaves the item in the default text colour. The item may not be in the view yet.
inline void set_item_tone(QAbstractItemView* view, QTableWidgetItem* item, const char* tone) {
  if (!*tone) return;
  follow_items(view);
  item->setData(kItemToneRole, QString::fromLatin1(tone));
  item->setForeground(theme_color(view, QString::fromLatin1(tone)));
}

inline void set_item_tone(QAbstractItemView* view, QListWidgetItem* item, const char* tone) {
  if (!*tone) return;
  follow_items(view);
  item->setData(kItemToneRole, QString::fromLatin1(tone));
  item->setForeground(theme_color(view, QString::fromLatin1(tone)));
}

inline void set_item_tone(QAbstractItemView* view, QTreeWidgetItem* item, int column, const char* tone) {
  if (!*tone) return;
  follow_items(view);
  item->setData(column, kItemToneRole, QString::fromLatin1(tone));
  item->setForeground(column, theme_color(view, QString::fromLatin1(tone)));
}

// The tone as a light wash behind the row's text (kRowTintAlpha).
inline void set_item_tint(QAbstractItemView* view, QTableWidgetItem* item, const char* tone) {
  if (!*tone) return;
  follow_items(view);
  item->setData(kItemTintRole, QString::fromLatin1(tone));
  item->setBackground(row_tint(view, QString::fromLatin1(tone)));
}

inline void set_item_tint(QAbstractItemView* view, QTreeWidgetItem* item, int column, const char* tone) {
  if (!*tone) return;
  follow_items(view);
  item->setData(column, kItemTintRole, QString::fromLatin1(tone));
  item->setBackground(column, row_tint(view, QString::fromLatin1(tone)));
}

}  // namespace rp::dashboard::ui
