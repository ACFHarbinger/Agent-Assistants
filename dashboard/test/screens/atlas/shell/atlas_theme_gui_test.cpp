// The Atlas on the theme, part by part as each part is moved. So far: the header bar and the
// drawer's tab bar. A control there carries no colours of its own: it asks the theme by name
// (a bar, a toggle), and what it is painted with is read off its pixels in each stock theme,
// with a person's own accent, and after the theme changes while the screen is open. The two
// bars wrap to keep their controls visible as text grows.
#include <QApplication>
#include <QFontInfo>
#include <QFrame>
#include <QImage>
#include <QLineEdit>
#include <QList>
#include <QPixmap>
#include <QPushButton>
#include <QToolButton>
#include <QVBoxLayout>

#include <cstdlib>
#include <iostream>
#include <string>

#include "core/theme.hpp"
#include "screens/atlas/shell/atlas_screen.hpp"
#include "support/isolated_settings.hpp"
#include "ui/theme/theme_colors.hpp"
#include "ui/theme/theme_metrics.hpp"

using namespace rp::dashboard;

namespace {

int g_checks = 0;
int g_failures = 0;

void check(bool cond, const std::string& label) {
  ++g_checks;
  if (cond) return;
  std::cerr << "FAIL: " << label << "\n";
  ++g_failures;
}

// What MainWindow::apply_theme_options does to its window.
void apply(QWidget* window, const ThemeOptions& options) {
  window->setProperty("theme_id", QString::fromStdString(options.theme_id));
  window->setProperty(ui::kThemeColorsProperty, ui::theme_colors_map(options));
  window->setProperty(ui::kThemeMetricsProperty, ui::theme_metrics_map(options));
  window->setStyleSheet(QString::fromStdString(stylesheet_for_theme(options)));
  QApplication::processEvents();
}

QColor token(const ThemeOptions& options, const char* name) {
  return QColor(QString::fromStdString(resolved_palette(options).at(name)));
}

template <typename Button>
Button* named(QWidget* root, const QString& text) {
  for (auto* button : root->findChildren<Button*>()) {
    if (button->text() == text) return button;
  }
  check(false, "no control named " + text.toStdString());
  std::exit(1);
}

// The fill of a control: a pixel inside its border, left of its text, at half its height.
QColor fill(QWidget* top, const QWidget* control) {
  const QImage image = top->grab().toImage();
  const QPoint at = control->mapTo(top, QPoint(3, control->height() / 2));
  return image.rect().contains(at) ? image.pixelColor(at) : QColor();
}

void expect_fill(QWidget* top, const QWidget* control, const QColor& want, const std::string& label) {
  const QColor got = fill(top, control);
  check(got == want, label + ": wanted " + want.name().toStdString() + ", painted " +
                         (got.isValid() ? got.name().toStdString() : std::string("nothing")));
}

// A sheet that sets sizes and no colour.
bool sizes_only(const QString& sheet) {
  for (const char* word : {"#", "rgb", "color", "background", "border"}) {
    if (sheet.contains(QLatin1String(word))) return false;
  }
  return true;
}

const char* const kHeaderToggles[] = {"Map", "2D Graph", "Undecided", "GDD: OFF", "Safe Share: Off", "Motion: ON"};
const char* const kTabs[] = {"Inspector", "Directory (0)", "Gaps (0)", "Changes", "Decisions", "Timeline"};

void check_names(QWidget* atlas) {
  auto* map_button = named<QPushButton>(atlas, QStringLiteral("Map"));
  auto* header = qobject_cast<QFrame*>(map_button->parentWidget());
  check(header && header->property("bar").toString() == QStringLiteral("true"), "the header is a bar");
  check(header && sizes_only(header->styleSheet()), "the header sets no colour of its own");
  for (const char* text : kHeaderToggles) {
    const auto* button = named<QPushButton>(atlas, QString::fromUtf8(text));
    check(button->isCheckable() && button->property("role").toString() == QStringLiteral("toggle"),
          std::string("header: ") + text + " is a toggle");
    check(button->styleSheet().isEmpty(), std::string("header: ") + text + " has no sheet of its own");
  }
  for (const char* text : {"Views ▾", "Tools ▾"}) {
    check(named<QToolButton>(atlas, QString::fromUtf8(text))->styleSheet().isEmpty(),
          std::string("header: ") + text + " has no sheet of its own");
  }
  // The ones not shown at first too (the nudge badge, the button that brings the drawer back).
  int toggles = 0;
  for (const auto* button : header->findChildren<QPushButton*>()) {
    const std::string name = button->text().toStdString();
    check(button->styleSheet().isEmpty(), "header: " + name + " has no sheet of its own");
    if (!button->isCheckable()) continue;
    ++toggles;
    check(button->property("role").toString() == QStringLiteral("toggle"), "header: " + name + " is a toggle");
  }
  check(toggles == 7, "the header has seven toggles, found " + std::to_string(toggles));
  for (const auto* edit : header->findChildren<QLineEdit*>()) {
    check(edit->styleSheet().isEmpty(), "header: the search field has no sheet of its own");
  }

  auto* tab = named<QPushButton>(atlas, QStringLiteral("Inspector"));
  auto* tab_bar = qobject_cast<QFrame*>(tab->parentWidget());
  check(tab_bar && tab_bar->property("bar").toString() == QStringLiteral("compact"), "the tabs are in a compact bar");
  check(tab_bar && sizes_only(tab_bar->styleSheet()), "the tab bar sets no colour of its own");
  const auto* collapse = named<QPushButton>(atlas, QString::fromUtf8("⇥"));
  check(sizes_only(collapse->styleSheet()), "the collapse button sets no colour of its own");
  check(!collapse->property("role").isValid(), "the collapse button is the theme's plain button");
  for (const char* text : kTabs) {
    const auto* button = named<QPushButton>(atlas, QString::fromUtf8(text));
    check(button->isCheckable() && button->property("role").toString() == QStringLiteral("toggle"),
          std::string("tab: ") + text + " is a toggle");
    check(button->styleSheet().isEmpty(), std::string("tab: ") + text + " has no sheet of its own");
  }
}

void check_paint(QWidget* top, QWidget* atlas, const ThemeOptions& options, const std::string& look) {
  apply(top, options);
  const QColor on = token(options, "accent_soft");
  const QColor off = token(options, "surface_alt");
  check(on != off, look + ": on and off are two colours in this theme");

  auto* map_button = named<QPushButton>(atlas, QStringLiteral("Map"));
  auto* graph_button = named<QPushButton>(atlas, QStringLiteral("2D Graph"));
  expect_fill(top, map_button->parentWidget(), token(options, "surface"), look + ", the header bar");
  check(map_button->isChecked() && !graph_button->isChecked(), look + ": the map is the view shown");
  expect_fill(top, map_button, on, look + ", Map (on)");
  expect_fill(top, graph_button, off, look + ", 2D Graph (off)");
  graph_button->click();
  QApplication::processEvents();
  expect_fill(top, graph_button, on, look + ", 2D Graph once chosen");
  expect_fill(top, map_button, off, look + ", Map once left");
  map_button->click();
  QApplication::processEvents();

  // Every toggle has the one look, whatever it switches.
  for (const char* text : {"Undecided", "GDD: OFF", "Safe Share: Off"}) {
    auto* button = named<QPushButton>(atlas, QString::fromUtf8(text));
    expect_fill(top, button, off, look + ", " + text + " (off)");
    button->setChecked(true);
    QApplication::processEvents();
    expect_fill(top, button, on, look + ", " + text + " (on)");
    button->setChecked(false);
    QApplication::processEvents();
  }
  expect_fill(top, named<QToolButton>(atlas, QString::fromUtf8("Views ▾")), token(options, "button_bg"),
              look + ", the Views menu button");

  auto* inspector = named<QPushButton>(atlas, QStringLiteral("Inspector"));
  expect_fill(top, inspector->parentWidget(), token(options, "surface"), look + ", the tab bar");
  expect_fill(top, inspector, on, look + ", the Inspector tab (shown)");
  for (const char* text : {"Gaps (0)", "Changes", "Decisions", "Timeline"}) {
    expect_fill(top, named<QPushButton>(atlas, QString::fromUtf8(text)), off, look + ", the " + text + " tab");
  }
  auto* gaps = named<QPushButton>(atlas, QStringLiteral("Gaps (0)"));
  gaps->click();
  QApplication::processEvents();
  expect_fill(top, gaps, on, look + ", the Gaps tab once chosen");
  expect_fill(top, inspector, off, look + ", the Inspector tab once left");
  inspector->click();
  QApplication::processEvents();
}

QList<int> control_widths(QWidget* atlas) {
  QList<int> widths;
  for (const char* text : kHeaderToggles) widths << named<QPushButton>(atlas, QString::fromUtf8(text))->width();
  for (const char* text : {"Views ▾", "Tools ▾"}) {
    widths << named<QToolButton>(atlas, QString::fromUtf8(text))->width();
  }
  for (const char* text : kTabs) widths << named<QPushButton>(atlas, QString::fromUtf8(text))->width();
  return widths;
}

void check_wrapping(QWidget* top, QWidget* atlas) {
  ThemeOptions options;
  options.theme_id = "velvet";
  apply(top, options);
  const QList<int> at_100 = control_widths(atlas);
  const int collapse_100 = named<QPushButton>(atlas, QString::fromUtf8("⇥"))->sizeHint().height();
  const int header_100 = named<QPushButton>(atlas, QStringLiteral("Map"))->parentWidget()->height();
  options.font_scale = 2.0;
  apply(top, options);
  const auto at_200 = control_widths(atlas);
  for (qsizetype i = 0; i < at_100.size(); ++i)
    check(at_200[i] > at_100[i], "each header and tab control grows with the text");
  check(named<QPushButton>(atlas, QStringLiteral("Map"))->parentWidget()->height() > header_100,
        "at 200% text the header grows to fit its rows");
  for (const char* name : {"atlasHeaderBar", "atlasDrawerTabs"}) {
    auto* bar = atlas->findChild<QFrame*>(name);
    QList<QRect> occupied;
    for (auto* control : bar->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly)) {
      if (!control->isVisible()) continue;
      const auto rect = control->geometry();
      check(bar->rect().contains(rect), "every control fits inside its bar at 200%");
      for (const auto& other : occupied)
        check(!other.intersects(rect), "controls do not overlap at 200%");
      occupied << rect;
    }
  }
  auto* collapse = named<QPushButton>(atlas, QString::fromUtf8("⇥"));
  check(collapse->sizeHint().height() > collapse_100, "the collapse button's glyph follows the text size, as it did");
  check(QFontInfo(collapse->font()).pixelSize() == ui::theme_px(collapse, QStringLiteral("fs_body")),
        "and is the app's text size, " + std::to_string(ui::theme_px(collapse, QStringLiteral("fs_body"))) +
            " px: got " + std::to_string(QFontInfo(collapse->font()).pixelSize()));
  options.font_scale = 1.0;
  apply(top, options);
  check(control_widths(atlas) == at_100, "and the sizes are the same again at 100%");
}

}  // namespace

int main(int argc, char** argv) {
  rp::dashboard::test::IsolatedSettings isolated_settings;
  QApplication app(argc, argv);

  QWidget top;
  auto* layout = new QVBoxLayout(&top);
  auto* atlas = new atlas_shell::AtlasWidget(&top);
  layout->addWidget(atlas);
  top.resize(1280, 800);
  top.show();
  QApplication::processEvents();

  check_names(atlas);
  check_wrapping(&top, atlas);
  for (const char* theme : {"velvet", "obsidian", "parchment"}) {
    ThemeOptions options;
    options.theme_id = theme;
    check_paint(&top, atlas, options, theme);
  }
  ThemeOptions own;
  own.theme_id = "obsidian";
  own.colors["obsidian"] = {{"accent", "#2f9e6b"}, {"surface_alt", "#20242c"}};
  check_paint(&top, atlas, own, "obsidian with a person's own accent");

  if (g_failures != 0) {
    std::cerr << g_failures << " of " << g_checks << " checks failed\n";
    return 1;
  }
  std::cout << "atlas_theme_gui_tests: " << g_checks << " checks passed\n";
  return 0;
}
